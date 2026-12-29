#pragma once
#include <filesystem>

namespace tonka {
    struct CampaignSupport {
        bool supported;
        bool requested = false;
    };
    // Return the directory of the completed pair, or empty to keep stock I/O.
    std::filesystem::path prepare(const std::filesystem::path& game, const std::filesystem::path& ini,
                                  bool pinForProcess = false, CampaignSupport* campaign = nullptr);
}
