#include "hooks/cursor_image.hpp"

#include <cmath>
#include <cstring>

#include <algorithm>
#include <fstream>
#include <span>

namespace hooks::cursor_image {
    namespace {
        using Bytes = std::vector<std::uint8_t>;
        using View  = std::span<const std::uint8_t>;
        struct InvalidAsset {};
        void require(bool valid) {
            if (!valid)
                throw InvalidAsset {};
        }
        auto u32(const std::uint8_t *p) -> std::uint32_t {
            std::uint32_t value;
            std::memcpy(&value, p, sizeof(value));
            return value;
        }

        // Dunia FAT2 v9 stores these small assets raw or as one LZO1X stream.
        // Bound both the input and output before copying even overlapping matches.
        auto unpack(View src, unsigned size) -> Bytes {
            Bytes out;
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
                while (!(byte = pop()))
                    mask += 255;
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

        // patch overrides common's lower resolution images and MouseCursor.feu.
        // CRC2 IDs are from the game's own Fire UI resource manifest.
        constexpr std::array<std::uint64_t, 9> ids {
            0x9cfb9746e03db15e, // cursor_pointer
            0xa7eaaebe8d55cf92,
            0xa7eaaebe8945cf92,
            0xa7eaaebe88f5cf92,
            0xa7eaaebe8a25cf92, // grab4..1
            0x003258b8aa11d709,
            0x32962544655e01d9,
            0xb68e169b6daf6e7c, // wheel, string, dot
            0xc820a72f6dce91d5  // MouseCursor.feu
        };
        using Assets = std::array<Bytes, ids.size()>;
        void read_archive(const std::filesystem::path &base, Assets &assets) {
            std::ifstream                fat(base.wstring() + L".fat", std::ios::binary);
            std::ifstream                dat(base.wstring() + L".dat", std::ios::binary);
            std::array<std::uint32_t, 6> header {};
            require(fat.read(reinterpret_cast<char *>(header.data()), sizeof header) &&
                    header[0] == 0x46415432 && header[1] == 9 && header[4] == 0 &&
                    header[5] <= 1000000);
            for (unsigned i = 0; i < header[5]; ++i) {
                std::array<std::uint32_t, 5> e {};
                require(!!fat.read(reinterpret_cast<char *>(e.data()), sizeof e));
                auto id = (std::uint64_t {e[0]} << 32) | e[1];
                auto it = std::find(ids.begin(), ids.end(), id);
                if (it == ids.end())
                    continue;
                auto &asset = assets[it - ids.begin()];
                if (!asset.empty())
                    continue;
                auto packed = e[4] & 0x3fffffff, size = e[2] >> 2;
                require(packed && packed <= 16384 && size <= 16384 && (e[2] & 3) <= 1);
                dat.seekg((std::int64_t {e[3]} << 2) | (e[4] >> 30));
                asset.resize(packed);
                require(!!dat.read(reinterpret_cast<char *>(asset.data()), packed));
                if (e[2] & 1)
                    asset = unpack(asset, size);
            }
        }

        auto rgb565(unsigned color) -> std::array<unsigned, 3> {
            const unsigned r = (color >> 11) & 31;
            const unsigned g = (color >> 5) & 63;
            const unsigned b = color & 31;
            return {(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)};
        }

        constexpr unsigned widths[]  = {64, 64, 64, 64, 64, 32, 8, 4};
        constexpr unsigned heights[] = {64, 64, 64, 64, 64, 64, 32, 4};
        auto decode(View xbt, unsigned width, unsigned height) -> std::vector<std::uint32_t> {
            require(xbt.size() == 164 + width * height && u32(xbt.data()) == 0x00584254 &&
                    u32(xbt.data() + 8) == 36 && u32(xbt.data() + 36) == 0x20534444 &&
                    u32(xbt.data() + 48) == height && u32(xbt.data() + 52) == width &&
                    u32(xbt.data() + 120) == 0x35545844);
            std::vector<std::uint32_t> pixels(width * height);
            const auto                *block = xbt.data() + 164;
            for (unsigned by = 0; by < height; by += 4) {
                for (unsigned bx = 0; bx < width; bx += 4, block += 16) {
                    std::array<unsigned, 8> alpha {block[0], block[1]};
                    const unsigned          steps = alpha[0] > alpha[1] ? 7 : 5;
                    for (unsigned i = 1; i < steps; ++i) {
                        alpha[i + 1] = ((steps - i) * alpha[0] + i * alpha[1]) / steps;
                    }
                    if (steps == 5) {
                        alpha[6] = 0;
                        alpha[7] = 255;
                    }
                    std::array<std::array<unsigned, 3>, 4> colors {
                        rgb565(block[8] | (block[9] << 8)),
                        rgb565(block[10] | (block[11] << 8))};
                    for (unsigned c = 0; c < 3; ++c) {
                        colors[2][c] = (2 * colors[0][c] + colors[1][c]) / 3;
                        colors[3][c] = (colors[0][c] + 2 * colors[1][c]) / 3;
                    }
                    std::uint64_t alpha_bits = 0;
                    for (unsigned i = 0; i < 6; ++i) {
                        alpha_bits |= std::uint64_t {block[2 + i]} << (8 * i);
                    }
                    auto color_bits = u32(block + 12);
                    for (unsigned i = 0; i < 16; ++i, alpha_bits >>= 3, color_bits >>= 2) {
                        const unsigned a   = alpha[alpha_bits & 7];
                        const auto    &rgb = colors[color_bits & 3];
                        pixels[(by + i / 4) * width + bx + i % 4] =
                            (a << 24) | ((rgb[0] * a / 255) << 16) | ((rgb[1] * a / 255) << 8) |
                            (rgb[2] * a / 255);
                    }
                }
            }

            return pixels;
        }
        // Fire uses the SWF MATRIX bit layout (signed 16.16 linear part, twip translations).
        void matrix(View bytes, Image::Layer &layer) {
            unsigned bit  = 0;
            auto     read = [&](unsigned count, bool sign = false) {
                require(count <= 24 && bit + count <= bytes.size() * 8);
                int value = 0;
                for (unsigned i = 0; i < count; ++i, ++bit)
                    value = value * 2 + ((bytes[bit / 8] >> (7 - bit % 8)) & 1);
                if (sign && count && value >= (1 << (count - 1)))
                    value -= 1 << count;
                return value;
            };
            auto pair = [&](float &x, float &y, float scale) {
                auto n = read(5);
                x      = static_cast<float>(read(n, true)) / scale;
                y      = static_cast<float>(read(n, true)) / scale;
            };
            layer.a = layer.d = 1;
            layer.b = layer.c = 0;
            if (read(1))
                pair(layer.a, layer.d, 65536);
            if (read(1))
                pair(layer.b, layer.c, 65536);
            pair(layer.x, layer.y, 20);
        }

        // Only sprite 31 of the 1.10 movie is needed. Its PlaceObject updates
        // persist between ShowFrame tags, including independently moving dots.
        void read_wheel(View movie, Image &image) {
            require(movie.size() == 6325 && u32(movie.data()) == 0x08464555 &&
                    u32(movie.data() + 1268) == 0x0010001f &&
                    u32(movie.data() + 2314) == 0x000d0020);
            auto                        stream = movie.subspan(1272, 1036);
            std::array<Image::Layer, 5> layers {};
            unsigned                    tick = 0;
            while (stream.size() >= 2) {
                unsigned header = stream[0] + 256u * stream[1];
                unsigned tag = header >> 6, length = header & 63;
                require(length + 2 <= stream.size());
                auto data = stream.subspan(2, length);
                stream    = stream.subspan(2 + length);
                if (!tag)
                    break;
                if (tag == 1) {
                    require(tick < image.wheel.size());
                    image.wheel[tick++] = layers;
                    continue;
                }
                require(tag == 26 || tag == 70 || tag == 28);
                auto pos = tag == 28 ? 0u : tag == 70 ? 2u : 1u;
                require(data.size() >= pos + 2);
                unsigned depth = data[pos] + 256u * data[pos + 1];
                require(depth <= 9 && (depth & 1));
                auto &layer = layers[depth / 2];
                if (tag == 28) {
                    layer = {};
                    continue;
                }
                pos += 2;
                if (data[0] & 2) {
                    require(data.size() >= pos + 2);
                    unsigned symbol = data[pos] + 256u * data[pos + 1];
                    require(symbol == 26 || symbol == 28 || symbol == 30);
                    layer.texture = 5 + (symbol - 26) / 2;
                    pos += 2;
                }
                require(layer.texture && (data[0] & 4));
                matrix(data.subspan(pos), layer);
            }
            require(tick == image.wheel.size());
        }

        using Pixel = std::array<float, 4>;
        auto sample(const Image &image, unsigned texture, float x, float y) -> Pixel {
            int   w = widths[texture], h = heights[texture];
            Pixel result {};
            if (x < 0 || y < 0 || x >= static_cast<float>(w) || y >= static_cast<float>(h))
                return result;
            x        = std::max(0.f, x - .5f);
            y        = std::max(0.f, y - .5f);
            int   ix = static_cast<int>(x), iy = static_cast<int>(y);
            float fx = x - static_cast<float>(ix), fy = y - static_cast<float>(iy);
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i) {
                    auto  pixel  = image.textures[texture][std::min(iy + j, h - 1) * w +
                                                           std::min(ix + i, w - 1)];
                    float weight = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
                    for (auto &v : result) {
                        v += static_cast<float>(pixel & 255) * weight;
                        pixel >>= 8;
                    }
                }
            return result;
        }

        auto wheel_pixel(const Image &image, unsigned tick, float x, float y) -> Pixel {
            Pixel result {};
            for (auto &layer : image.wheel[tick]) {
                auto t = layer.texture;
                if (!t)
                    continue;
                float det = layer.a * layer.d - layer.b * layer.c;
                if (std::abs(det) < .00001f)
                    continue;
                float dx = (x - 12) / .7f - layer.x, dy = (y - 23) / .7f - layer.y;
                float u = (dx * layer.d - dy * layer.c) / det + static_cast<float>(widths[t]) * .5f;
                float v =
                    (dy * layer.a - dx * layer.b) / det + static_cast<float>(heights[t]) * .5f;
                auto src = sample(image, t, u, v);
                for (unsigned i = 0; i < 4; ++i)
                    result[i] = src[i] + result[i] * (1 - src[3] / 255);
            }
            return result;
        }
    } // namespace

    auto load(const std::filesystem::path &data_directory) -> std::optional<Image> {
        try {
            Assets assets;
            read_archive(data_directory / "patch", assets);
            read_archive(data_directory / "common", assets);
            Image image;
            read_wheel(assets.back(), image);
            for (unsigned i = 0; i < image.textures.size(); ++i)
                image.textures[i] = decode(assets[i], widths[i], heights[i]);
            return image;
        } catch (const InvalidAsset &) {
            return std::nullopt;
        }
    }

    auto frame(State state, unsigned elapsed_ms) -> unsigned {
        auto tick = static_cast<unsigned>(std::uint64_t {elapsed_ms} * 30 / 1000);
        if (state == State::grab)
            return 1 + std::min(tick, 4u);
        if (state == State::wait)
            return 6 + tick % 16;
        return 0;
    }
    auto create(const Image &image, int size, unsigned index) -> HCURSOR {
        if (size < 16 || size > 256 || index >= frame_count)
            return nullptr;
        // Sprite 32: normal, five grab placements (grab4 is used twice),
        // then a looping prayer wheel scaled to 70% at (12,23).
        constexpr unsigned texture[] = {0, 1, 1, 2, 3, 4};
        constexpr int      rise[]    = {0, 0, 2, 3, 4, 5};
        constexpr float    alpha[]   = {256, 128, 179, 205, 243, 256};
        bool               wait      = index >= 6;
        int                hot_x     = MulDiv(wait ? 12 : index ? 8 : 0, size, 32);
        int                hot_y     = MulDiv(wait ? 12 : rise[index], size, 32);
        float              scale     = 32.f / static_cast<float>(size);
        if (wait)
            size = MulDiv(size, 48, 32);
        const int  stride = ((size + 15) / 16) * 2;
        Bytes      mask_bits(stride * size);
        BITMAPINFO info {};
        info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth       = size;
        info.bmiHeader.biHeight      = -size;
        info.bmiHeader.biPlanes      = 1;
        info.bmiHeader.biBitCount    = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void      *bits              = nullptr;
        const auto color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (color == nullptr) {
            return nullptr;
        }
        auto *pixels = static_cast<std::uint32_t *>(bits);

        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x) {
                float px            = (static_cast<float>(x) + .5f) * scale,
                      py            = (static_cast<float>(y) + .5f) * scale;
                auto  color_sample  = wait ? wheel_pixel(image,
                                                         index - 6,
                                                         px - static_cast<float>(hot_x) * scale,
                                                         py - static_cast<float>(hot_y) * scale)
                                           : sample(image, texture[index], px * 2, py * 2);
                float opacity       = wait ? 1.f : alpha[index] / 256;
                std::uint32_t pixel = 0;
                for (unsigned i = 0; i < 4; ++i)
                    pixel |=
                        static_cast<std::uint32_t>(std::min(255.f, color_sample[i] * opacity + .5f))
                        << (8 * i);
                pixels[y * size + x] = pixel;
                if (!(pixel >> 24))
                    mask_bits[y * stride + x / 8] |= static_cast<std::uint8_t>(0x80 >> (x % 8));
            }
        const auto mask   = CreateBitmap(size, size, 1, 1, mask_bits.data());
        HCURSOR    cursor = nullptr;
        if (mask != nullptr) {
            ICONINFO icon {FALSE, static_cast<DWORD>(hot_x), static_cast<DWORD>(hot_y), mask, color};
            cursor = static_cast<HCURSOR>(CreateIconIndirect(&icon));
            DeleteObject(mask);
        }
        DeleteObject(color);
        return cursor;
    }
} // namespace hooks::cursor_image
