#pragma once
#include <filesystem>
namespace config {
    struct Settings {
        bool logging, systemDetection, skipIntro, flipModel, allowTearing;
    };
    Settings read(const std::filesystem::path &path);
} // namespace config
