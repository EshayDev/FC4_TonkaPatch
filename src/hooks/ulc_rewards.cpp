#include "hooks/ulc_rewards.hpp"
#include "logger.hpp"

#include <Windows.h>
#include <cstring>
#include <safetyhook/mid_hook.hpp>
#include <utility>

namespace {
    safetyhook::MidHook rewardHook;

    // OfflineServiceData.bin supplies a nine-bit mask for reward slots 8-16.
    // Force every bit so Ubisoft Connect rewards are owned offline even when
    // the cache is missing or was written for a different account name.
    void grantRewards(safetyhook::Context &ctx) {
        ctx.r9 = 0x1ff00;
    }

    bool install() {
        auto base = reinterpret_cast<unsigned char *>(GetModuleHandleW(L"FC64.dll"));
        if (!base)
            return false;
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != 0x5c6150fe || nt->OptionalHeader.SizeOfImage != 0x376f000)
            return false;

        constexpr unsigned char expected[] = {
            0x48, 0x8b, 0x87, 0x90, 0x00, 0x00, 0x00, // mov rax, [rdi+90h]
            0x41, 0x85, 0xd1,                         // test r9d, edx
            0x0f, 0x97, 0xc1,                         // seta cl
            0x42, 0x88, 0x4c, 0x00, 0x10,             // mov [rax+r8+10h], cl
        };
        if (std::memcmp(base + 0x10d1858, expected, sizeof(expected)))
            return false;
        auto hook = safetyhook::MidHook::create(base + 0x10d1858, grantRewards);
        if (!hook)
            return false;
        rewardHook = std::move(*hook);
        return true;
    }
}

void InstallUlcRewards() {
    if (install())
        log::get()->info("ULC Rewards: enabled offline Ubisoft Connect rewards");
    else
        log::get()->warn("ULC Rewards: unsupported build or hook failure, keeping original reward cache");
}
