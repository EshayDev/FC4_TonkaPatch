#include "game/addresses.hpp"

#include <Windows.h>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

#include "logger.hpp"

namespace {
    using Code = std::span<unsigned char>;

    Code engineCode(unsigned char *base, const IMAGE_NT_HEADERS64 *nt) {
        const auto *section = IMAGE_FIRST_SECTION(nt);
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
            if (std::memcmp(section->Name, ".text", 6) || !(section->Characteristics & IMAGE_SCN_MEM_EXECUTE))
                continue;
            const auto size = nt->OptionalHeader.SizeOfImage;
            if (section->VirtualAddress >= size || section->Misc.VirtualSize > size - section->VirtualAddress)
                return {};
            Code code(base + section->VirtualAddress, section->Misc.VirtualSize);
            // Never certify uniqueness across a partially readable section.
            for (auto *p = code.data(); p < code.data() + code.size();) {
                MEMORY_BASIC_INFORMATION region{};
                constexpr DWORD readable = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
                if (!VirtualQuery(p, &region, sizeof(region)) || region.State != MEM_COMMIT ||
                    (region.Protect & PAGE_GUARD) || !(region.Protect & readable))
                    return {};
                p = static_cast<unsigned char *>(region.BaseAddress) + region.RegionSize;
            }
            return code;
        }
        return {};
    }

    unsigned char *unique(Code code, std::string_view pattern, size_t offset) {
        std::vector<int> bytes;
        while (!pattern.empty()) {
            const auto token = pattern.substr(0, pattern.find(' '));
            int value = -1;
            if (token != "?") {
                const auto end = token.data() + token.size();
                const auto parsed = std::from_chars(token.data(), end, value, 16);
                if (parsed.ec != std::errc{} || parsed.ptr != end || value < 0 || value > 255)
                    return nullptr;
            }
            bytes.push_back(value);
            pattern.remove_prefix(token.size() + (token.size() < pattern.size()));
        }
        if (offset >= bytes.size() || bytes.size() > code.size() || bytes.front() < 0)
            return nullptr;

        unsigned char *match = nullptr;
        const auto limit = code.data() + code.size() - bytes.size() + 1;
        for (auto *p = code.data(); p < limit; ++p) {
            p = static_cast<unsigned char *>(std::memchr(p, bytes.front(), limit - p));
            if (!p)
                break;
            if (!std::equal(bytes.begin(), bytes.end(), p, [](int b, unsigned char actual) {
                    return b == -1 || b == actual;
                }))
                continue;
            if (match)
                return nullptr;
            match = p + offset;
        }
        return match;
    }

    // Both pickup callbacks follow an existing conditional branch. Check its
    // destination as well as the instructions around the comparison.
    template<size_t N>
    unsigned char *branch(Code code, unsigned char *site, size_t length, const unsigned char (&expected)[N]) {
        if (!site)
            return nullptr;
        int32_t displacement;
        std::memcpy(&displacement, site + length - sizeof(displacement), sizeof(displacement));
        const auto target = site - code.data() + static_cast<ptrdiff_t>(length) + displacement;
        if (target < 0 || static_cast<size_t>(target) + N > code.size() ||
            std::memcmp(code.data() + target, expected, N))
            return nullptr;
        return code.data() + target;
    }

    // Verify the three RIP-relative names and the LoadLibraryW import, not
    // just the shape of FC64's two consecutive GetProcAddress lookups.
    bool detectorLoader(unsigned char *base, size_t size, const unsigned char *site) {
        if (!site)
            return false;
        const auto matches = [&](size_t end, const auto &expected) {
            int32_t displacement;
            std::memcpy(&displacement, site + end - 4, sizeof(displacement));
            const auto offset = site - base + static_cast<ptrdiff_t>(end) + displacement;
            if (offset < 0 || static_cast<size_t>(offset) + sizeof(expected) > size)
                return false;
            unsigned char bytes[sizeof(expected)];
            return ReadProcessMemory(GetCurrentProcess(), base + offset, bytes, sizeof(bytes), nullptr) &&
                   !std::memcmp(bytes, &expected, sizeof(bytes));
        };
        const auto loader = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
        return loader && matches(7, L"systemdetection64.dll") && matches(17, loader) &&
               matches(24, "GetHardwareInstance") && matches(56, "GetScoreInstance");
    }

    game::Addresses resolve() {
        game::Addresses a;
        auto *base = reinterpret_cast<unsigned char *>(GetModuleHandleW(L"FC64.dll"));
        if (!base)
            return a;
        const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
        const auto code = engineCode(base, nt);
        if (code.empty())
            return a;
        const auto find = [&](const char *name, std::string_view pattern, size_t offset = 0) {
            auto *site = unique(code, pattern, offset);
            if (!site)
                log::get()->warn("FC64: missing or ambiguous signature for {}", name);
            return site;
        };

        // MOV RDX,[rip+disp32] before the sub-resolution flag and dimensions.
        // This lookup, unlike the mid-hooks, was never restricted to 1.10.
        const auto *load = find("videoSettings", "48 8B 15 ? ? ? ? 4C 89 B4 24 ? ? ? ? 4C 89 BC 24 ? ? ? ? 75 ? 83 7A 60 00 44 8B 42 64 44 8B 4A 68");
        if (load) {
            int32_t displacement;
            std::memcpy(&displacement, load + 3, sizeof(displacement));
            const auto slot = load - base + 7 + displacement;
            MEMORY_BASIC_INFORMATION region{};
            if (slot >= 0 && static_cast<size_t>(slot) + sizeof(void *) <= nt->OptionalHeader.SizeOfImage &&
                slot % alignof(void *) == 0 && VirtualQuery(base + slot, &region, sizeof(region)) &&
                region.State == MEM_COMMIT && !(region.Protect & PAGE_GUARD) &&
                (region.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)))
                a.videoSettings = base + slot;
        }

        // The packed Steam revision has different hook compatibility. Keep
        // the original 1.10 restriction for code hooks, not address lookup.
        if (nt->FileHeader.TimeDateStamp != 0x5c6150fe || nt->OptionalHeader.SizeOfImage != 0x376f000)
            return a;

        auto *detector = find("detectorLoader",
            "48 8D 0D ? ? ? ? 49 89 7B F0 FF 15 ? ? ? ? 48 8D 15 ? ? ? ? 48 8B C8 48 89 05 ? ? ? ? "
            "FF 15 ? ? ? ? FF D0 48 8B 0D ? ? ? ? 48 8D 15 ? ? ? ? 48 89 05 ? ? ? ? FF 15 ? ? ? ? FF D0");
        if (detectorLoader(base, nt->OptionalHeader.SizeOfImage, detector))
            a.detectorCall = detector + 11;

        a.keyboard = find("keyboard", "48 8B CB FF 57 68 48 8B 7C 24 38 48 8B 5C 24 30 85 C0 79 39");
        a.splash = find("splash", "44 89 5C 24 20 FF 15 ? ? ? ? 48 8D 55 90 48 8D 4D 88 45 33 C0");
        a.clip = find("clip", "48 8D 54 24 28 48 8B CB FF 15 ? ? ? ? 48 8D 4C 24 20 FF 15 ? ? ? ? 48 83 C4 30 5B C3", 19);
        a.mapSample = find("mapSample", "41 8B C0 2B 82 50 03 00 00 44 89 82 50 03 00 00 89 82 58 03 00 00");
        a.mapPan = find("mapPan", "40 53 48 83 EC 50 0F B6 81 5D 01 00 00 0F 28 D9 48 8B D9 84 C0");

        a.audioUpdate = find("audioUpdate", "0F 2F 05 ? ? ? ? 76 CD 8B 44 24 50 80 64 8A 08 F8 89 44 8A 04");
        a.audioReset = find("audioReset", "0F 2F 05 ? ? ? ? 76 DB 8B 44 24 48 80 64 8A 08 F8 48 8B 7C 24 40");
        a.mouse = find("mouse", "83 BD 8C 00 00 00 00 0F 95 C3 FF 52 08 48 8B CE 88 98 40 01 00 00", 16);
        a.rewards = find("rewards", "48 8B 87 90 00 00 00 41 85 D1 0F 97 C1 42 88 4C 00 10");

        a.resetPickup = find("resetPickup", "48 89 AE 34 01 00 00 89 AE 3C 01 00 00 48 89 AE 40 01 00 00");
        a.rememberDrop = find("rememberDrop", "44 89 BD 34 01 00 00 EB 07 44 89 B5 34 01 00 00 4C 8B 74 24 28");
        a.autoLoot = find("autoLoot", "83 BF 34 01 00 00 00 0F 84 ? ? ? ? 48 8B CD E8 ? ? ? ? 84 C0 0F 85");
        a.beginPickup = find("beginPickup", "8B 96 34 01 00 00 44 3B ED 44 0F 43 ED 41 3B D5 73 4C");
        a.checkCapacity = find("checkCapacity", "3B DE 0F 8D ? ? ? ? 2B F3 85 F6 0F 8E ? ? ? ? 83 B8 04 01 00 00 00");
        a.endPickup = find("endPickup", "48 8B 57 68 44 38 BA 04 02 00 00 75 27 48 8D 4F 70");
        a.emptyPickup = branch(code, a.autoLoot, 13, {0x48,0x8b,0x06,0x48,0x8d,0x54,0x24,0x70,0x48,0x8b,0xcf});
        a.capacityExit = branch(code, a.checkCapacity, 8, {0x48,0x8b,0x87,0xa0,0,0,0,0x48,0x8b,0x88,0x20,0x01,0,0});

        a.attach = find("attach", "33 C9 EB 05 B9 01 00 00 00 FF 15 ? ? ? ? 4C 8D 5C 24 70 48 8B C3 49 8B 5B 30", 15);
        a.visibility = find("visibility", "44 0F B6 C2 48 8D 54 24 20 E8 ? ? ? ? 48 8B 03 33 D2 48 8B CB FF 50 28");
        a.clipReady = find("clipReady", "48 89 43 10 44 0F B6 43 18 48 8B 4B 10 48 8D 54 24 20 E8 ? ? ? ? 48 83 C4 30", 9);
        a.animation = find("animation", "89 51 1C 85 D2 74 40 FF CA 74 20 FF CA 75 4F 4C 8B 05");
        a.detachClip = find("detachClip", "48 89 5C 24 08 57 48 83 EC 40 48 83 79 08 00 48 8D 05 ? ? ? ? 48 8B D9 48 89 01 0F 84");
        return a;
    }
}

const game::Addresses &game::addresses() {
    static const Addresses sites = resolve();
    return sites;
}
