"""Compile supported A3 replacement trees to ordered TTFCB1 operations."""

import itertools
import re
import struct
import zlib


def check(node, *allowed):
    for key in node.attrib:
        if key not in allowed and not (node.tag in ("field", "primarykey") and key.startswith("value-")):
            raise ValueError(f"unsupported {node.tag} attribute: {key}")
    if node.tag not in ("field", "primarykey") and (node.text or "").strip():
        raise ValueError(f"unexpected text in {node.tag}")
    if any((child.tail or "").strip() for child in node):
        raise ValueError(f"unexpected content in {node.tag}")


def hash_of(node):
    value = node.get("hash", "")
    if not re.fullmatch("[0-9a-fA-F]{8}", value):
        raise ValueError(f"invalid {node.tag} hash: {value!r}")
    return value.upper()


def payload(node):
    allowed = ("hash", "name", "type")
    if node.tag == "primarykey":
        allowed += ("removeparent",)
    check(node, *allowed)
    if len(node):
        raise ValueError(f"unsupported nested {node.tag} content")
    kind = node.get("type", "BinHex").lower()
    text = node.text or ""
    formats = {"int32": "i", "enum": "i", "id64": "Q", "float32": "f", "vector3": "3f"}
    try:
        if kind == "binhex" and text.strip():
            data = bytes.fromhex(text)
        elif kind == "string":
            data = text.encode("utf-8") + b"\0"
        elif kind == "computehash32":
            data = struct.pack("<I", zlib.crc32(text.encode("utf-8")))
        elif kind == "boolean" and text.strip().lower() in ("true", "false", "0", "1"):
            data = bytes([text.strip().lower() in ("true", "1")])
        elif kind in formats:
            values = [float(v) for v in text.split(",")] if kind in ("float32", "vector3") else [int(text)]
            data = struct.pack("<" + formats[kind], *values)
        else:
            raise ValueError
    except (ValueError, OverflowError, struct.error):
        raise ValueError(f"invalid or unsupported {kind} value: {text[:60]!r}") from None
    return data.hex().upper()


def write_recipe(root, output, relative, header=True):
    for node in root.iter():
        attrs = {key.lower(): value for key, value in node.attrib.items()}
        if len(attrs) != len(node.attrib):
            raise ValueError(f"duplicate {node.tag} attribute")
        node.attrib = attrs
    check(root)
    for node in root:
        if node.tag not in ("replaces", "templates", "name", "description", "games", "category",
                            "owncategory", "defaultinclude", "parentdir", "onlyones",
                            "headerpicture1", "headerpicture2"):
            raise ValueError(f"unsupported replacement section: {node.tag}")
    templates = {}
    for group in root.findall("templates"):
        check(group)
        for template in group:
            check(template, "id")
            name = template.get("id")
            if template.tag != "template" or not name or name in templates or not len(template):
                raise ValueError(f"invalid or duplicate template: {name}")
            templates[name] = template

    if header:
        output.write("TTFCB1\n")
    ids = itertools.count(1)
    operations = 0

    def emit(path, operation, data=""):
        nonlocal operations
        operations += 1
        output.write(f"{target}\t{'/'.join(path)}\t{operation}\t{data}\n")

    def visit(children, path, inserting=False):
        for child in children:
            if child.tag == "field":
                emit(path, hash_of(child), payload(child))
            elif child.tag == "template" and not inserting:
                check(child, "id")
                name = child.get("id")
                if len(child) or name not in templates:
                    raise ValueError(f"invalid template reference: {name}")
                visit(templates[name], path, True)
            elif child.tag == "object":
                visit_object(child, path, inserting)
            else:
                raise ValueError(f"unsupported replacement element: {child.tag}")

    def visit_object(node, parent, inserting):
        check(node, "hash", "name", "count", "addnode", "clearnodebeforeinsert")
        segment = hash_of(node)
        keys = node.findall("primarykey")
        edits = [child for child in node if child.tag != "primarykey"]
        if inserting or "addnode" in node.attrib:
            if (node.get("addnode", "1") != "1" or keys or "count" in node.attrib
                    or "clearnodebeforeinsert" in node.attrib):
                raise ValueError("unsupported insertion selector")
            path = parent + [f"{segment}@{next(ids)}"]
            emit(path, "+")
            visit(edits, path, True)
            return
        if "count" in node.attrib:
            index = node.get("count")
            if keys or not re.fullmatch("[0-9]+", index) or int(index) > 0xffffffff:
                raise ValueError(f"invalid object index: {index}")
            segment += f"#{int(index)}"
        clear = node.get("clearnodebeforeinsert", "0")
        if clear not in ("0", "1"):
            raise ValueError("invalid clearNodeBeforeInsert")
        for key in keys or [None]:
            selector = segment
            if key is not None:
                # AMR's menu recipe identifies a child by object hash and
                # element name instead of a field on ModelsForLoad.
                named = re.fullmatch(r'name="(Attachments_[0-9a-fA-F]+)"', key.text or "")
                if named and key.get("removeparent") == "1" and not edits and clear == "0":
                    name = named[1].encode()
                    if int(hash_of(key), 16) != zlib.crc32(name):
                        raise ValueError("mismatched attachment identifier")
                    emit(parent + [segment, f"{hash_of(key)}:0D55F1A5={name.hex()}00"], "-")
                    continue
                selector += f":{hash_of(key)}={payload(key)}"
                if key.get("removeparent", "0") != "0":
                    if key.get("removeparent") != "1" or edits or clear != "0":
                        raise ValueError("unsupported removeParent combination")
                    emit(parent + [selector], "-")
                    continue
            path = parent + [selector]
            if clear == "1":
                emit(path, "!")
            # Exported weapon trees include empty, unmodified sibling branches.
            elif not edits and (keys or "count" in node.attrib):
                raise ValueError("object selector without edits")
            visit(edits, path)

    groups = root.findall("replaces")
    if not groups:
        raise ValueError("missing Replaces")
    for group in groups:
        check(group)
        if not len(group):
            raise ValueError("empty Replaces")
        for replace in group:
            check(replace, "requiredfile")
            targets = [relative(value.strip()).lower()
                       for value in replace.get("requiredfile", "").split(",")]
            # Some A3s put keyed scope selectors before the edit tree as siblings.
            scope = []
            for node in replace:
                if (node.tag != "object" or len(node) != 1 or node[0].tag != "primarykey"
                        or "removeparent" in node[0].attrib):
                    break
                check(node, "hash", "name")
                scope.append(f"{hash_of(node)}:{hash_of(node[0])}={payload(node[0])}")
            for target in targets:
                if (replace.tag != "replace" or not target.endswith(".fcb") or "/" not in target
                        or target.startswith("__unknown/")):
                    raise ValueError(f"unsupported replacement target: {target}")
                before = operations
                visit(replace[len(scope):], scope)
                if operations == before:
                    raise ValueError(f"no edits for {target}")
