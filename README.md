# FC4_TonkaPatch

**TonkaPatch** is an ASI plugin for Far Cry 4 (2014) that can:

- Skip the startup videos.
- Reduce the splash screen wait and remove hardware detection flicker.
- Enable flip-model borderless presentation for VRR and uncapped framerates.

## Installation

Place `FC4_TonkaPatch.asi`, `FC4_TonkaPatch.ini` and the included DLLs beside the game's executable.

Configure settings in `FC4_TonkaPatch.ini`.

## Building

Use CMake 3.28 or newer, Git and Visual Studio 2026 with Desktop development with C++ and ClangCL.

```powershell
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
cmake --install build/x64 --config Release --prefix out
```

## Acknowledgements

- [PlayDay](https://github.com/playday3008) for [PatchFix](https://github.com/playday3008/PatchFix).
- [ThirteenAG](https://github.com/ThirteenAG) for [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader)
- [cursey](https://github.com/cursey) for [safetyhook](https://github.com/cursey/safetyhook).
- [metayeti](https://github.com/metayeti) for [mINI](https://github.com/metayeti/mINI).
- [gabime](https://github.com/gabime) for [spdlog](https://github.com/gabime/spdlog).
