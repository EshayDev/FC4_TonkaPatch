#pragma once
#include <Windows.h>
#include <array>
#include <cstring>
#include <span>
#include <string_view>

namespace tonka {
// scubrah's Campaign Co-op for FC4 1.10. The two storefront builds have
// different layouts. No addresses or executable bytes are read from packs.
class CampaignCoop {
    struct Edit {
        DWORD steam, ubi;
        std::string_view expected, replacement;
    };
    static constexpr Edit edits[] = {
        {0x9f1759, 0x9f11f9, {"\x74\x0d\x83\xf8\x14\x74\x08\x83\xf8\x0b\x74\x03",12},
                             {"\x90\x90\x83\xf8\x14\x90\x90\x83\xf8\x0b\x90\x90",12}},
        {0x9f7dc4, 0x9f7964, {"\x74\x33\x66\x66\x0f\x1f\x84\x00",8}, "\xeb"},
        {0x9f859a, 0x9f813a, "\x74\x03\xb0\x01\xc3\x48\x8b\x89", {"\x90\x90\xb0\x00",4}},
        {0x9fe603, 0x9fe1a3, "\x74\x78\x53\x48\x81\xec\x30\x01", "\xeb"},
        {0xa12ce0, 0xa12920, "\x48\x89\x5c\x24\x20\x55\x56\x57", "\xc3"},
        {0x108d9c9, 0x108d739, "\x74\x10\x4c\x8d\x46\x38\x48\x8d", "\xeb"},
        {0x2811d94, 0x2811ae4, "ArenaNetworkComponent", "X"},
    };
    std::span<BYTE> image;
    DWORD stamp;
    BYTE* target(const Edit& edit) const {
        return image.data() + (stamp == 0x5c6150fe ? edit.steam : edit.ubi);
    }
public:
    CampaignCoop(std::span<BYTE> bytes, DWORD timestamp) : image(bytes), stamp(timestamp) {}
    bool supported() const {
        if (image.size() != 0x376f000 || (stamp != 0x5c6150fe && stamp != 0x5c488907)) return false;
        for (const auto& edit : edits)
            if (std::memcmp(target(edit),edit.expected.data(),edit.expected.size())) return false;
        return true;
    }
    bool apply() const {
        if (!supported()) return false;
        // Acquire all pages before writing anything. Restore in reverse order.
        std::array<DWORD, std::size(edits)> protection{};
        size_t acquired = 0;
        for (const auto& edit : edits) {
            if (!VirtualProtect(target(edit),edit.replacement.size(),PAGE_EXECUTE_READWRITE,
                                &protection[acquired])) break;
            ++acquired;
        }
        const bool ready = acquired == std::size(edits);
        if (ready) {
            for (const auto& edit : edits) {
                std::memcpy(target(edit),edit.replacement.data(),edit.replacement.size());
                FlushInstructionCache(GetCurrentProcess(),target(edit),edit.replacement.size());
            }
        }
        while (acquired) {
            const auto& edit = edits[--acquired];
            DWORD ignored{};
            VirtualProtect(target(edit),edit.replacement.size(),protection[acquired],&ignored);
        }
        return ready;
    }
};
}
