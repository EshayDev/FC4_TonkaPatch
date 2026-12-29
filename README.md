# FC4_TonkaPatch

**TonkaPatch** is an ASI plugin for Far Cry 4 (2014) that can:

- Skip the startup videos.
- Disable mouse acceleration.
- Fix sound effects remaining muffled after loading or changing locations.
- Prevent dropped weapons from losing magazine rounds when picked back up.
- Unlock Ubisoft Connect rewards when playing offline.
- Reduce mouse latency in menus while keeping the original animated cursors.
- Restore Windows key shortcuts and allow the mouse to leave menus on multi-monitor setups.
- Reduce the splash screen wait and remove hardware detection flicker.
- Reduce CPU overhead on processors with many cores.
- Enable flip-model borderless presentation for VRR and uncapped framerates.
- Sharpen repeating textures at steep viewing angles with 16x anisotropic filtering.
- Upscale or apply native resolution anti-aliasing with NVIDIA DLSS, AMD FSR or Intel XeSS.
- Generate additional frames with NVIDIA DLSS, AMD FSR or Intel XeSS Frame Generation.
- Reduce input latency during frame generation with NVIDIA Reflex, AMD Anti-Lag 2 or Intel XeLL.

## Installation & Config

Only Far Cry 4 v1.10.0 is supported.

Place `FC4_TonkaPatch.asi`, `FC4_TonkaPatch.ini` and the included DLLs beside the game's executable.

Configure settings in `FC4_TonkaPatch.ini`.

## Building

Use CMake 4.2 or newer, Git and Visual Studio 2026 with Desktop development with C++ and ClangCL.

```powershell
cmake --preset windows-x64-release
cmake --build --preset windows-x64-release
cmake --install build/x64 --config Release --prefix out
```

## Acknowledgements

- [PlayDay](https://github.com/playday3008) for [PatchFix](https://github.com/playday3008/PatchFix).
- [s1910238061](https://github.com/s1910238061) for [FarCry4-DLSS](https://github.com/s1910238061/FarCry4-DLSS).
- [AMD](https://github.com/GPUOpen-LibrariesAndSDKs) for the [FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) and [Anti-Lag 2 SDK](https://github.com/GPUOpen-LibrariesAndSDKs/AntiLag2-SDK).
- [Intel](https://github.com/intel) for the [XeSS SDK](https://github.com/intel/xess).
- [NVIDIA](https://github.com/NVIDIA) for the [DLSS SDK](https://github.com/NVIDIA/DLSS) and [Streamline](https://github.com/NVIDIA-RTX/Streamline).
- [ThirteenAG](https://github.com/ThirteenAG) for [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [cursey](https://github.com/cursey) for [safetyhook](https://github.com/cursey/safetyhook).
- [metayeti](https://github.com/metayeti) for [mINI](https://github.com/metayeti/mINI).
- [gabime](https://github.com/gabime) for [spdlog](https://github.com/gabime/spdlog).
