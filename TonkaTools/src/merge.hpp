#pragma once
#include "archive.hpp"
#include <map>
#include <optional>
#include <string>

namespace tonka {
    struct Recipe {
        std::filesystem::path file;
        std::string pack;
        size_t priority;
    };
    struct MergePlan {
        std::vector<Recipe> recipes;
        std::vector<std::filesystem::path> sources;
        std::map<uint64_t, size_t> wholeFiles;
        static constexpr uint64_t managers = 0xb4b3d6433b18746aULL;
        std::optional<ArchiveEntry> campaignManagers;

        void addSources(const std::filesystem::path& data, std::vector<std::filesystem::path>& inputs);
        void apply(const std::filesystem::path& spool, std::vector<ArchiveEntry>& entries) const;
    };
}
