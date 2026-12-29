# FC4_TonkaTools

Load Far Cry 4 mod packs in a configurable order without replacing the game's archives.

## Installation & Config

Place `FC4_TonkaTools.asi` and `FC4_TonkaTools.ini` beside `FarCry4.exe` with Ultimate ASI Loader. TonkaPatch is not required.

Put each pack in its own folder under `data_win32\TonkaTools`. Use game-relative loose files or a FAT/DAT pair named after the folder. A matching archive takes precedence over loose files. Flat FAT/DAT pairs are also supported.

Launch once to discover packs. Move whole sections in `FC4_TonkaTools.ini` to change priority. The first enabled pack wins conflicting files or fields. Check `FC4_TonkaTools.log` for conflicts. Restart after changes.

An optional `pack.ini` can set the display name and suggest an initial position using folder IDs. Existing sections keep their order.

```ini
[Pack]
Name=Loading Screen Music Fix
Description=Restore music on loading screens.
Before=audio_overhaul
Enabled=true
```

## Importing FCModInstaller mods

Use Python 3.11 or newer to import a standalone A3 or split a collection into individual packs. Run these examples from the game folder with the source files in the current directory.

```powershell
python tools/import_a3.py example.a3 -o data_win32/TonkaTools
python tools/import_a3.py _FC4_GoldenPath.bin --list
python tools/import_a3.py _FC4_GoldenPath.bin -o data_win32/TonkaTools --only "Loading Screen Music Fix.a3"
python tools/import_a3.py _FC4_GoldenPath.bin -o data_win32/TonkaTools --only "FOV Scaler.a3" --fov 100 100 100 100
```

Omit `--only` to import all supported packs with their default selections. Review mutually exclusive choices before playing. Existing packs are never overwritten.

FOV Scaler takes common, takedown, vehicle and weapon FOV in that order (75–130 in steps of 5). Leave the game's FOV Scale slider in the middle.

The importer supports file replacements, compatible FCB edits, shop and HUD database edits, and Golden Path translations. Keep each generated `.tonka-fcb` file with its pack. Independent field edits merge automatically. For translations outside the game folder, pass `--data-dir` with the path to `data_win32`.

## Campaign Co-op

Back up both saves and check that vanilla co-op works first. Both players need Far Cry 4 1.10 and scubrah's Campaign Co-op download. From the game folder, point the importer at either edition's extracted data folder:

```powershell
python tools/import_campaign_coop.py "Campaign Co-op [scubrah]\Steam\Far Cry 4\data_win32" --data-dir data_win32 -o data_win32/TonkaTools
```

Launch once, then enable `[Campaign Co-op (scubrah)]` below E3 2014 Lighting and FOV Scaler on both PCs and restart. Leave the original game files in place. **Shangri-La is unavailable while enabled, and the first mission there is skipped.**

For a new campaign, each player must reach the checkpoint past the first red door after dinner before joining.

## Building

From this directory with Visual Studio 2026 and ClangCL:

```powershell
cmake -S . -B ../build/tt -G "Visual Studio 18 2026" -A x64 -T ClangCL
cmake --build ../build/tt --config Release
ctest --test-dir ../build/tt -C Release
cmake --install ../build/tt --config Release --prefix ../out/FC4_TonkaTools
```

## Acknowledgements

- scubrah for Campaign Co-op.

- [ThirteenAG](https://github.com/ThirteenAG) for [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [metayeti](https://github.com/metayeti) for [mINI](https://github.com/metayeti/mINI).
- [gabime](https://github.com/gabime) for [spdlog](https://github.com/gabime/spdlog).
