#include "init.hpp"

#include <Windows.h>

#include "logger.hpp"

#include "config/settings.hpp"
#include "early/skip_intro.hpp"
#include "early/system_detection.hpp"
#include "hooks/flip_model.hpp"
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
    if (settings.skipIntro)
        InstallSkipIntro();
    if (settings.systemDetection)
        InstallSystemDetection();
    if (settings.flipModel)
        InstallFlipModel(settings.allowTearing);
    logger->info("{} initialized", plugin::output_name);
}
