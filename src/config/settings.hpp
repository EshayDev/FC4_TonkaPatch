#pragma once
#include <filesystem>
namespace config {
    struct Settings {
        bool logging, systemDetection, skipIntro, flipModel, allowTearing;
        unsigned jobThreads; // Zero leaves the scheduler at its native default.
        bool anisotropicFiltering;
        int upscaler, quality, frameMethod; // -1 quality selects native resolution.
        bool mouseInput;
        bool fixMuffledAudio;
        bool fixMagazineLoss;
        bool hardwareCursor;
        bool unlockUlcRewards;
        bool windowsShortcuts, freeMenuCursor, fixTaskbar;
    };
    Settings read(const std::filesystem::path &path);
} // namespace config
