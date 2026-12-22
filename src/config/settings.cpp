#include "config/settings.hpp"

#include <mini/ini.h>

config::Settings config::read(const std::filesystem::path &path) {
    mINI::INIStructure ini;
    mINI::INIFile(path).read(ini);
    const auto enabled = [&](const char *section, const char *key = "Enabled") {
        const auto value = ini.get(section).get(key);
        return value.empty() || !_stricmp(value.c_str(), "true") ||
               !_stricmp(value.c_str(), "yes") || value == "1";
    };
    return {enabled("Logging"),
            enabled("System Detection"),
            enabled("Skip Intro"),
            enabled("Flip Model"),
            enabled("Flip Model", "AllowTearing")};
}
