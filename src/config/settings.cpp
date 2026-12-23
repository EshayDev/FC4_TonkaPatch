#include "config/settings.hpp"

#include <charconv>
#include <cstring>

#include <mini/ini.h>

config::Settings config::read(const std::filesystem::path &path) {
    mINI::INIStructure ini;
    mINI::INIFile(path).read(ini);
    const auto enabled = [&](const char *section, const char *key = "Enabled") {
        const auto value = ini.get(section).get(key);
        return value.empty() || !_stricmp(value.c_str(), "true") ||
               !_stricmp(value.c_str(), "yes") || value == "1";
    };
    unsigned   workers = 0;
    const auto jobs    = ini.get("Job Threads");
    if (!jobs.get("Enabled").empty() && enabled("Job Threads")) {
        const auto value  = jobs.get("Workers");
        const auto end    = value.data() + value.size();
        const auto parsed = std::from_chars(value.data(), end, workers);
        if (parsed.ec != std::errc {} || parsed.ptr != end || workers < 4 || workers > 32)
            workers = 0;
    }
    const auto method = [](const std::string &name) {
        if (!_stricmp(name.c_str(), "DLSS")) return 1;
        if (!_stricmp(name.c_str(), "FSR")) return 2;
        if (!_stricmp(name.c_str(), "XeSS")) return 3;
        return 0;
    };
    const auto upscaling = ini.get("Upscaling");
    int provider = method(upscaling.get("Method"));
    const auto mode = upscaling.get("Mode");
    constexpr const char *qualities[] = {"Quality", "Balanced", "Performance", "Ultra Performance",
                                         "Ultra Quality", "Ultra Quality Plus"};
    int quality = -1;
    for (int i = 0; i < (provider == 3 ? 6 : 4); ++i)
        if (!_stricmp(mode.c_str(), qualities[i]))
            quality = i;
    if (quality < 0 && !mode.empty() && _stricmp(mode.c_str(), "Native"))
        provider = 0;
    const bool flip = enabled("Flip Model");
    return {enabled("Logging"),
            enabled("System Detection"),
            enabled(ini.has("Intro Skip") ? "Intro Skip" : "Skip Intro"),
            flip,
            enabled("Flip Model", "AllowTearing"),
            workers,
            enabled("Anisotropic Filtering"),
            provider, quality, flip ? method(ini.get("Frame Generation").get("Mode")) : 0,
            enabled("Mouse Input"),
            enabled("Audio", "FixMuffledAudio"),
            enabled("Weapons", "FixMagazineLoss"),
            enabled("Hardware Cursor"),
            enabled("ULC Rewards"),
            enabled("Window Management", "WindowsShortcuts"),
            enabled("Window Management", "FreeMenuCursor"),
            enabled("Window Management", "FixTaskbar")};
}
