#pragma once

#include <cstdint>

#include <array>
#include <filesystem>
#include <optional>
#include <vector>

#include <Windows.h>

namespace hooks::cursor_image {
    enum class State { normal, grab, wait };
    inline constexpr unsigned frame_count = 22;

    struct Image {
        struct Layer {
            float    a, b, c, d, x, y;
            unsigned texture;
        };
        std::array<std::vector<std::uint32_t>, 8> textures;
        std::array<std::array<Layer, 5>, 16>      wheel {};
    };

    auto load(const std::filesystem::path &data_directory) -> std::optional<Image>;
    auto frame(State state, unsigned elapsed_ms) -> unsigned;

    // Size is the pointer width in screen pixels. Caller owns the cursor.
    auto create(const Image &image, int size, unsigned index) -> HCURSOR;
} // namespace hooks::cursor_image
