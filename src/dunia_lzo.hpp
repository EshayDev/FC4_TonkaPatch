#pragma once
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace dunia {
    struct InvalidAsset : std::runtime_error {
        InvalidAsset() : std::runtime_error("Malformed Dunia asset") {}
    };

    // Dunia FAT2 v9 stores these small assets raw or as one LZO1X stream.
    // Bound both the input and output before copying even overlapping matches.
    inline std::vector<std::uint8_t> unpack(std::span<const std::uint8_t> src, unsigned size) {
        auto require = [](bool ok) { if (!ok) throw InvalidAsset{}; };
        std::vector<std::uint8_t> out;
        out.reserve(size);
        auto pop = [&]() -> unsigned {
            require(!src.empty());
            auto byte = src.front();
            src       = src.subspan(1);
            return byte;
        };
        auto extend = [&](unsigned n, unsigned mask) {
            if (n)
                return n;
            unsigned byte;
            while (!(byte = pop())) {
                require(mask <= size);
                mask += 255;
            }
            return mask + byte;
        };
        auto literals = [&](unsigned count) {
            require(count <= src.size() && count <= size - out.size());
            out.insert(out.end(), src.begin(), src.begin() + count);
            src = src.subspan(count);
        };
        unsigned previous = 0;
        if (!src.empty() && src.front() > 17) {
            previous = pop() - 17;
            literals(previous);
        }
        while (true) {
            unsigned token = pop(), length, distance, tail = token & 3;
            if (token < 16 && !previous) {
                previous = extend(token, 15) + 3;
                literals(previous);
                continue;
            }
            if (token < 16) {
                length   = previous < 4 ? 2 : 3;
                distance = (previous < 4 ? 1 : 2049) + (token >> 2) + 4 * pop();
            } else if (token >= 64) {
                length   = (token >> 5) + 1;
                distance = 1 + ((token >> 2) & 7) + 8 * pop();
            } else {
                unsigned mask = token >= 32 ? 31 : 7;
                length        = extend(token & mask, mask) + 2;
                unsigned word = pop();
                word |= pop() << 8;
                tail     = word & 3;
                distance = word >> 2;
                if (token >= 32)
                    ++distance;
                else {
                    distance += (token & 8) << 11;
                    if (!distance) {
                        require(token == 17 && !tail && src.empty() && out.size() == size);
                        return out;
                    }
                    distance += 16384;
                }
            }
            require(distance <= out.size() && length <= size - out.size());
            while (length--)
                out.push_back(out[out.size() - distance]);
            literals(tail);
            previous = tail;
        }
    }
} // namespace dunia
