"""Convert FC4 loose-file and FCB replacement A3s into TonkaTools packs.

    python import_a3.py _FC4_GoldenPath.bin --list
    python import_a3.py _FC4_GoldenPath.bin -o staging --only "Loading Screen Music Fix.a3"
    python import_a3.py example.a3 -o staging

Omit --only to convert all supported packages. Review the output before installing:
dependencies, exclusive groups and pack order must be managed manually.
"""

import argparse
import io
import re
import shutil
import struct
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path, PureWindowsPath
from zipfile import BadZipFile, ZipFile

from a3_fcb import write_recipe
from a3_assets import reader
import a3_oasis


def cstring(stream):
    data = bytearray()
    while len(data) < 4096:
        char = stream.read(1)
        if char == b"\0":
            return data.decode("utf-8")
        if not char:
            break
        data.extend(char)
    raise ValueError("invalid IMCF string")


def entries(path):
    size = path.stat().st_size
    if path.suffix.lower() == ".a3":
        return [(path.name, 0, size)]
    with path.open("rb") as stream:
        if stream.read(7) != b"IMCF\x04\x02\x00":
            raise ValueError("expected an FC4 IMCF v2 collection or .a3")
        cstring(stream)  # collection title
        count, = struct.unpack("<I", stream.read(4))
        index = []
        for _ in range(count):
            name = cstring(stream)
            offset, length = struct.unpack("<16xQQ", stream.read(32))
            if offset + length > size:
                raise ValueError(f"{name}: truncated IMCF entry")
            index.append((name, offset, length))
        if any(offset < stream.tell() for _, offset, _ in index):
            raise ValueError("IMCF payload overlaps directory")
        return index


def relative(name):
    name = name.replace("\\", "/")
    for part in name.split("/"):
        if (not part or part.endswith((" ", ".")) or PureWindowsPath(part).is_reserved()
                or re.search(r'[<>:"|?*\x00-\x1f]', part)):
            raise ValueError(f"unsafe path: {name!r}")
    return name


def line(value):
    return " ".join(re.sub(r"\[/?\w+[^\]]*\]", "", value).split())


def configure_fov(root, binary, replacement, values):
    # This profile is implemented by TonkaTools itself. Never execute arbitrary
    # binary replacements from a downloaded package or change FC64 on disk.
    pairs = [(node.findtext("findbytes"), node.findtext("replacebytes"))
             for node in binary.findall("binaryreplaces/binaryreplace")]
    if (root.findtext("name") != "FOV Scaler" or binary.findtext("file") != r"bin\FC64.dll"
            or pairs != [(a.hex().upper(), b.hex().upper()) for a, b in (
                (b"FOVAngleAtMinSpeed", b"FOVAngleAtMaxSpeed"), (b"FOVScaleFactor", b"XOVScaleFactor"))]):
        raise ValueError("unsupported binary profile")
    if not values:
        raise ValueError("specify --fov COMMON TAKEDOWN VEHICLE WEAPON")
    options = dict(zip(("CommonFOV", "TDFOV", "VehicleFOV", "WeaponFOV"), map(str, values), strict=True))
    for option in root.findall("options/option"):
        if options.get(option.get("ID")) not in [item.get("value") for item in option]:
            raise ValueError("invalid FOV selection")
    for node in replacement.iter():
        if node.tag == "field" and node.text and node.text.startswith("{"):
            key = node.text[1:-1]
            if key not in options:
                raise ValueError("unknown FOV option")
            node.text = options[key]
        # Golden Path has a stray character after the pawn block.
        if node.get("name") == "CCameraPawnComponent" and (node.tail or "").strip() == "z":
            node.tail = None


def convert(archive, destination, fallback, selected=True, read_asset=None, fov=None):
    files = {}
    for entry in archive.infolist():
        if entry.is_dir():
            continue
        key = relative(entry.filename).casefold()
        if key in files:
            raise ValueError(f"duplicate member: {key}")
        files[key] = entry
    documents = {}
    replacements = []
    for key in list(files):
        name = key.split("/")[-1]
        if not re.fullmatch(r"info(_.*)?\.xml", name):
            continue
        if name not in ("info.xml", "info_replace.xml", "info_binary.xml") or name in documents:
            raise ValueError(f"requires installer processing: {key}")
        doc = ET.fromstring(archive.read(files.pop(key)))
        for element in doc.iter():
            element.tag = element.tag.lower()
        games = [g.text for g in doc.findall("games/game")]
        if games and "FC4" not in games:
            raise ValueError("not an FC4 package")
        if doc.find("dependencies") is not None:
            raise ValueError("requires options or dependencies")
        if name == "info_replace.xml":
            replacements.append(doc)
        else:
            documents[name] = doc
    if "info.xml" not in documents and not replacements:
        raise ValueError("missing info.xml or info_replace.xml")
    root = documents["info.xml"] if "info.xml" in documents else replacements[0]
    binary = documents.get("info_binary.xml")
    if binary is not None and len(replacements) == 1:
        configure_fov(root, binary, replacements[0], fov)
    elif binary is not None or root.find(".//option") is not None:
        raise ValueError("requires options or binary edits")
    if "info.xml" in documents and root.find("replaces") is not None:
        raise ValueError("unexpected replacements in info.xml")

    mappings = []
    sources = set()
    for pair in root.findall("pairs/pair"):
        if (pair.findtext("fromdatfile") or "").strip():
            if (pair.findtext("fromdatfile") == "patch.fat" and pair.findtext("source") == pair.findtext("target")
                    and any(r.get("RequiredFile", "").lower().replace("\\", "/") ==
                            pair.findtext("source", "").lower().replace("\\", "/")
                            for doc in replacements for r in doc.findall("replaces/replace"))):
                continue
            raise ValueError("requires original game data")
        source = relative(pair.findtext("source", "").strip()).casefold()
        if source not in files:
            raise ValueError(f"missing source: {source}")
        sources.add(source)
        mappings.append((files[source], relative(pair.findtext("target", "").strip())))
    # A3s may combine explicit renames with a game-relative tree.
    for key, entry in files.items():
        if "/" in key and key not in sources and not key.endswith((".bak", "_decompiled.lua", ".arkc.xml")):
            mappings.append((entry, relative(entry.filename)))
    if not mappings and not replacements:
        raise ValueError("no game files")

    # Only publish complete packs. Never merge with a previous import.
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        stage = Path(temp) / "pack"
        stage.mkdir()
        rows = io.StringIO()
        generated = 0
        for replacement in replacements:
            groups = replacement.findall("replaces")
            if any(r.get("RequiredFile", "").strip().lower().endswith("oasisstrings_compressed.bin")
                   for group in groups for r in group):
                if not read_asset:
                    raise ValueError("requires a game data directory")
                generated += a3_oasis.convert(replacement, stage, read_asset)
                continue
            for group in groups:
                for edit in list(group):
                    if edit.get("RequiredFile", "").lower().endswith(".ndb"):
                        import a3_ndb
                        a3_ndb.write_recipe(edit, rows, relative)
                        group.remove(edit)
                if not len(group):
                    replacement.remove(group)
            if replacement.find("replaces") is not None:
                write_recipe(replacement, rows, relative, header=False)
        if rows.tell():
            with (stage / ".tonka-fcb").open("x", encoding="utf-8", newline="\n") as output:
                output.write("TTFCB1-FOV\n" if binary is not None else "TTFCB1\n")
                output.write(rows.getvalue())
            generated += 1
        if not mappings and not generated:
            raise ValueError("no supported edits")
        title = line(root.findtext("name", "")) or fallback
        description = line(root.findtext("description", ""))
        # Collections can contain mutually exclusive variants.
        default = root.findtext("defaultinclude", "false").strip().lower() == "true"
        enabled = selected or (default and root.find("onlyones") is None)
        hint = "Before=increased_max_altitude_for_gyrocopter\n" if binary is not None else ""
        (stage / "pack.ini").write_text(
            f"[Pack]\nName={title}\nDescription={description}\nEnabled={str(enabled).lower()}\n{hint}",
            encoding="utf-8")
        seen = set()
        for entry, target in mappings:
            key = target.casefold()
            # FCMI groups unnamed assets by extension. TonkaTools reads
            # their archive IDs directly, without the extra directory.
            if key.startswith("__unknown/"):
                raw = re.fullmatch(r"__unknown/(?:[a-z0-9_]+/)?([0-9a-f]{16})(\.[a-z0-9_.]+)?", key)
                if not raw:
                    raise ValueError(f"invalid raw asset ID: {target}")
                key = "__unknown/" + raw[1]
                target = key + (raw[2] or "")
            if "/" not in key or key in seen:
                raise ValueError(f"unsupported or duplicate target: {target}")
            seen.add(key)
            path = stage / target
            path.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(entry) as src, path.open("xb") as dst:
                shutil.copyfileobj(src, dst)
        if destination.exists():
            raise ValueError(f"already exists: {destination}")
        stage.rename(destination)
    return len(mappings) + generated


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--list", action="store_true", help="list original package names")
    mode.add_argument("-o", "--output", type=Path, help="parent directory for converted packs")
    parser.add_argument("--only", action="append", help="exact package filename (repeatable)")
    parser.add_argument("--data-dir", type=Path, help="original data_win32 directory (defaults to output parent)")
    parser.add_argument("--fov", nargs=4, type=int, choices=range(75, 131, 5),
                        metavar=("COMMON", "TAKEDOWN", "VEHICLE", "WEAPON"))
    args = parser.parse_args()
    index = entries(args.input)
    if args.only:
        wanted = {name.casefold() for name in args.only}
        index = [item for item in index if item[0].casefold() in wanted]
        missing = wanted.difference(name.casefold() for name, _, _ in index)
        if missing:
            parser.error("not found: " + ", ".join(sorted(missing)))
    if args.list:
        for name, _, _ in index:
            print(name)
        return 0
    args.output.mkdir(parents=True, exist_ok=True)
    imported = 0
    read_asset = reader(args.data_dir or args.output.parent)
    with args.input.open("rb") as stream:
        for name, offset, length in index:
            try:
                if not name.lower().endswith(".a3"):
                    raise ValueError("not A3")
                stem = relative(name)[:-3]
                pack_id = relative(re.sub("[^a-z0-9]+", "_", stem.lower()).strip("_"))
                stream.seek(offset)
                with ZipFile(io.BytesIO(stream.read(length))) as archive:
                    count = convert(archive, args.output / pack_id, stem,
                                    bool(args.only) or args.input.suffix.lower() == ".a3", read_asset, args.fov)
                print(f"{name} -> {pack_id} ({count} files)")
                imported += 1
            except (BadZipFile, ET.ParseError, OSError, RuntimeError, ValueError) as error:
                print(f"Skipped {name}: {error}", file=sys.stderr)
    print(f"Imported {imported} of {len(index)} packages.")
    return 0 if imported and (not args.only or imported == len(index)) else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, struct.error) as error:
        sys.exit(str(error))
