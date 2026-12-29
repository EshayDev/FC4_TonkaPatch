"""Import scubrah's Campaign Co-op data as a disabled TonkaTools pack.

    python import_campaign_coop.py "mod/Steam/Far Cry 4/data_win32" --data-dir data_win32 -o data_win32/TonkaTools

Both input directories must contain the original patch_hd.fat and patch_hd.dat.
Only archive data is imported. No executable or DLL is read or installed.
"""

import argparse
import hashlib
import struct
import sys
import tempfile
from pathlib import Path

from a3_assets import unpack


# The runtime profile is specific to this release and its stock Steam baseline.
# Verify the exact bytes used for extraction, not just the FAT or entry count.
SCUBRAH = (
    "83ea57982a202a8c2b433fd9f9c2774c32309039af0025f63dbe1e0ae1ef4852",
    "afb7523eb34c565ad5670760e11d741724dbecc7575f04b6767452e94ec686c2",
)
STOCK = (
    "b8ac46fa7c96683475a5ec44505b2a4e99ead113dc1db2a892d0994fe657ec25",
    "82ad7b4befae8bebb6a340d089e13bfbfc9abff070b9985aed7ecdfbe5d6800d",
)


def verified(path, expected):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f"Unsupported patch_hd archive (SHA-256 mismatch): {path}")
    return data


def archive(directory, hashes):
    fat = verified(directory / "patch_hd.fat", hashes[0])
    dat = verified(directory / "patch_hd.dat", hashes[1])
    # Both verified FAT v9 indexes have a single table and an eight-byte trailer.
    assets = {}
    for high, low, meta, location, packed in struct.iter_unpack("<5I", fat[24:-8]):
        key = (high << 32) | low
        offset = (location << 2) | (packed >> 30)
        size = packed & 0x3fffffff
        if key in assets or offset + size > len(dat) or (meta & 3) > 1:
            raise ValueError(f"Invalid archive entry: {key:016x}")
        assets[key] = (meta, memoryview(dat)[offset:offset + size])
    return assets


def payload(entry):
    meta, data = entry
    return unpack(data, meta >> 2) if meta & 1 else data


def adapt_skip(data):
    # SimpleNode:Reload saves the completed Shangri-La skip, then abandons
    # whichever mission is active three seconds later. Keep the save and
    # timer cleanup without asking the game to restore a checkpoint.
    call = b"\tAbandonMission()\r\n"
    script = bytes(data)
    if script.count(call) != 1 or b"CampaignPrimarySoftSave();\r\n" + call not in script:
        raise ValueError("Unexpected Campaign Co-op skip script")
    script = script.replace(call, b"")
    start = script.index(b"\tself.skipRunning = 0")
    end = script.index(b"\tif (self.skippedMission == 1)", start)
    # A hidden giver alone is not evidence that the player is in Shangri-La.
    # Do not start a locked mission or replay one already completed.
    skip = b"""    self.skippedMission = 0
    local manager = CMissionManager.GetInstance()
    local giver = manager:GetMissionIdFromScriptName("GIV_100_MAIN")
    local story = manager:GetMissionIdFromScriptName("SLA_010_MAIN")
    local function active(id)
        local state = manager:GetMissionState(id)
        return state == "Running" or state == "Hidden"
    end
    if manager:GetMissionState(story) ~= "Completed" and
       (active(story) or manager:GetMissionState(giver) == "Running") then
        for _, id in ipairs({giver, story}) do
            if active(id) then
                manager:SetMissionState(id, "Completed")
                if manager:GetMissionState(id) == "Completed" then
                    self.skippedMission = 1
                end
            end
        end
    end
"""
    return script[:start] + skip.replace(b"\n", b"\r\n") + script[end:]


def adapt_completion(data):
    # The generic co-op event also replays Running -> Completed, even on
    # the host that just completed the mission. Preserve other missions and
    # client synchronization, but don't re-open either half of this skip.
    script = bytes(data)
    start = script.index(b"function Mission:Event_Completed()\r\n")
    end = script.index(b"\tself:StopListeningEvents()", start)
    handler = b"""function Mission:Event_Completed()
    local manager = CMissionManager.GetInstance()
    local skip = self.missionId == manager:GetMissionIdFromScriptName("GIV_100_MAIN") or
                 self.missionId == manager:GetMissionIdFromScriptName("SLA_010_MAIN")
    if not skip then
        manager:SetMissionState(self.missionId, "Running")
        manager:SetMissionState(self.missionId, "Completed")
    elseif manager:GetMissionState(self.missionId) ~= "Completed" then
        manager:SetMissionState(self.missionId, "Completed")
    end
"""
    return script[:start] + handler.replace(b"\n", b"\r\n") + script[end:]


def convert(source, stock, output):
    destination = output / "campaign_coop"
    if destination.exists():
        raise ValueError(f"Already exists: {destination}")
    mod = archive(source, SCUBRAH)
    original = archive(stock, STOCK)
    added = mod.keys() - original.keys()
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as temp:
        stage = Path(temp) / destination.name
        loose = stage / "__unknown"
        loose.mkdir(parents=True)
        changed = 0
        for key, entry in mod.items():
            data = payload(entry)
            if key not in added:
                if data == payload(original[key]):
                    continue
                changed += 1
            if key == 0xa2215c678811adf7:
                data = adapt_skip(data)
            elif key == 0x37ceed7f53ddfd0a:
                data = adapt_completion(data)
            path = loose / f"{key:016x}"
            path.write_bytes(data)
            if path.read_bytes() != data:
                raise ValueError(f"Payload verification failed: {path.name}")
        (stage / "pack.ini").write_text(
            "[Pack]\nName=Campaign Co-op (scubrah)\nEnabled=false\nCampaignCoop=scubrah\n"
            "After=e3_2014_lighting,fov_scaler\nDescription=Enable co-op story missions and skip Shangri-La.\n",
            encoding="utf-8")
        stage.rename(destination)
    print(f"{destination}: {len(added)} new, {changed} changed, "
          f"{len(mod) - len(added) - changed} unchanged (skipped).")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path, help="Campaign Co-op data_win32 directory (either edition)")
    parser.add_argument("--data-dir", type=Path, required=True, help="stock data_win32 directory")
    parser.add_argument("-o", "--output", type=Path, required=True, help="parent directory for the pack")
    args = parser.parse_args()
    convert(args.source, args.data_dir, args.output)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, struct.error) as error:
        sys.exit(str(error))
