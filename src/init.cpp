#include "init.hpp"

#include <Windows.h>

#include "logger.hpp"

#include "config/settings.hpp"
#include "rendering/backend.hpp"
#include "early/launch.hpp"
#include "early/system_detection.hpp"
#include "hooks/anisotropic_filtering.hpp"
#include "hooks/flip_model.hpp"
#include "hooks/hardware_cursor.hpp"
#include "hooks/window_management.hpp"
#include "hooks/mouse_input.hpp"
#include "hooks/audio.hpp"
#include "hooks/ulc_rewards.hpp"
#include "hooks/weapon_swap.hpp"
#include "plugin_info.hpp"

void init::install() {
    wchar_t     path[MAX_PATH];
    const DWORD size = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!size || size >= MAX_PATH)
        return;
    const std::filesystem::path exe(path);
    if (_wcsicmp(exe.filename().c_str(), L"FarCry4.exe"))
        return;
    const auto folder   = exe.parent_path();
    const auto ini      = folder / L"FC4_TonkaPatch.ini";
    const auto settings = config::read(ini);
    if (settings.logging)
        log::init((folder / L"FC4_TonkaPatch.log").native());
    const auto logger = log::get();
    logger->info("{} v{} initializing", plugin::output_name, plugin::version::string);
    if (settings.logging) {
        const auto utf8 = ini.u8string();
        logger->trace("INI loaded from {}", reinterpret_cast<const char *>(utf8.c_str()));
    }
    logger->info("SystemDetection: {}, SkipIntro: {}, FlipModel: {} (AllowTearing: {})",
                 settings.systemDetection,
                 settings.skipIntro,
                 settings.flipModel,
                 settings.allowTearing);
    bool usePresenter = false;
    if (settings.upscaler || settings.frameMethod) {
        fc4::rendering::Options options;
        options.quality = settings.quality;
        const auto available = [&](int method, bool frames) {
            const auto has = [&](const wchar_t *name) { return std::filesystem::is_regular_file(folder / name); };
            switch (method) {
            case 1:
                if (!frames) return has(L"nvngx_dlss.dll");
                for (auto name : {L"sl.interposer.dll", L"sl.common.dll", L"sl.dlss_g.dll",
                                  L"sl.reflex.dll", L"sl.pcl.dll", L"nvngx_dlssg.dll"})
                    if (!std::filesystem::is_regular_file(folder / L"streamline" / name))
                        return false;
                return true;
            case 2: return has(L"amd_fidelityfx_dx12.dll");
            case 3: return frames ? has(L"libxess_fg.dll") && has(L"libxell.dll") : has(L"libxess.dll");
            default: return true;
            }
        };
        if (available(settings.upscaler, false)) options.method = settings.upscaler;
        else logger->warn("Upscaling: missing runtime, keeping native rendering");
        if (available(settings.frameMethod, true)) options.frame_method = settings.frameMethod;
        else logger->warn("Frame Generation: missing runtime, keeping standard presentation");
        if (!fc4::rendering::start(options))
            logger->warn("Upscaling: backend unavailable, keeping native rendering");
        else
            usePresenter = options.frame_method != 0;
    }
    if (settings.skipIntro || settings.jobThreads || usePresenter)
        InstallLaunchOptions(settings.skipIntro, settings.jobThreads);
    if (settings.systemDetection)
        InstallSystemDetection();
    if (settings.mouseInput)
        InstallMouseInput();
    if (settings.fixMuffledAudio)
        InstallAudioFix();
    if (settings.fixMagazineLoss)
        InstallWeaponSwapFix();
    if (settings.unlockUlcRewards)
        InstallUlcRewards();
    if (settings.anisotropicFiltering)
        InstallAnisotropicFiltering();
    if (usePresenter)
        logger->info("FlipModel: leaving presentation to Frame Generation");
    else if (settings.flipModel)
        InstallFlipModel(settings.allowTearing);
    InstallWindowManagement(settings.windowsShortcuts, settings.fixTaskbar, settings.freeMenuCursor);
    if (settings.hardwareCursor || settings.freeMenuCursor)
        InstallHardwareCursor(folder.parent_path() / L"data_win32", settings.hardwareCursor);
    logger->info("{} initialized", plugin::output_name);
}
