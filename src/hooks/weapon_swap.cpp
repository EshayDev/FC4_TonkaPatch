#include "hooks/weapon_swap.hpp"
#include "logger.hpp"

#include <Windows.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <safetyhook/mid_hook.hpp>
#include <utility>

namespace {
    using Context = safetyhook::Context;
    struct Drop {
        uintptr_t pickup, owner;
        uint32_t rounds;
    };
    struct Restore {
        uintptr_t state;
        uint32_t rounds;
        ULONGLONG deadline;
    };
    thread_local std::array<Drop, 64> drops{};
    thread_local size_t nextDrop{};
    thread_local Restore restoring{};
    uintptr_t base{};

    uint32_t roundsAt(uintptr_t address) {
        return *reinterpret_cast<const uint32_t *>(address);
    }

    Drop *findDrop(uintptr_t pickup) {
        for (auto &drop : drops)
            if (drop.pickup == pickup)
                return &drop;
        return nullptr;
    }

    void resetPickup(Context &ctx) {
        // A new pickup can reuse an old component's address.
        if (auto drop = findDrop(ctx.rsi))
            *drop = {};
    }

    void rememberDrop(Context &ctx) {
        // This store happens AFTER FC4 pools compatible ammunition. Never
        // restore the pre-swap count, which would duplicate transferred rounds.
        auto drop = findDrop(ctx.rbp);
        if (!drop)
            drop = &drops[nextDrop++ % drops.size()];
        *drop = {ctx.rbp, ctx.r13, static_cast<uint32_t>(ctx.r15)};
    }

    void autoLoot(Context &ctx) {
        auto drop = findDrop(ctx.rdi);
        if (drop && drop->owner == ctx.rbp && drop->rounds == roundsAt(ctx.rdi + 0x134))
            ctx.rip = base + 0xae7021; // Same exit as an empty pickup.
    }

    void beginPickup(Context &ctx) {
        restoring = {};
        auto drop = findDrop(ctx.rsi);
        if (!drop)
            return;
        if (drop->owner == ctx.r12 && drop->rounds && drop->rounds == roundsAt(ctx.rsi + 0x134) &&
            drop->rounds <= static_cast<uint32_t>(ctx.rbp)) {
            const auto state = *reinterpret_cast<const uintptr_t *>(ctx.r15 + 0xa0);
            restoring = {state, drop->rounds, GetTickCount64() + 250};
        }
        *drop = {};
    }

    void checkCapacity(Context &ctx) {
        // Attachment restoration can briefly report the base magazine size
        // several times. Skip both the clamp and its reserve refund, but only
        // for the exact pending count already accepted by the pickup path.
        if (restoring.state == ctx.rax && restoring.rounds == static_cast<uint32_t>(ctx.rsi) &&
            static_cast<int32_t>(ctx.rbx) < static_cast<int32_t>(ctx.rsi) &&
            roundsAt(ctx.rax + 0x104) == 0 && GetTickCount64() <= restoring.deadline)
            ctx.rip = base + 0xd94ae6;
    }

    void endPickup(Context &ctx) {
        if (restoring.state == ctx.rdi)
            restoring = {};
    }

    struct Site {
        uintptr_t rva;
        void (*callback)(Context &);
        unsigned char expected[8];
    };
    constexpr Site sites[] = {
        {0xae9d50, resetPickup,   {0x48,0x89,0xae,0x34,0x01,0x00,0x00,0x89}},
        {0xad9600, rememberDrop,  {0x44,0x89,0xbd,0x34,0x01,0x00,0x00,0xeb}},
        {0xae6f22, autoLoot,      {0x83,0xbf,0x34,0x01,0x00,0x00,0x00,0x0f}},
        {0xae71d3, beginPickup,   {0x8b,0x96,0x34,0x01,0x00,0x00,0x44,0x3b}},
        {0xd94a49, checkCapacity, {0x3b,0xde,0x0f,0x8d,0x95,0x00,0x00,0x00}},
        {0xd8ca09, endPickup,     {0x48,0x8b,0x57,0x68,0x44,0x38,0xba,0x04}},
    };
    std::array<safetyhook::MidHook, std::size(sites)> hooks;

    bool install() {
        base = reinterpret_cast<uintptr_t>(GetModuleHandleW(L"FC64.dll"));
        if (!base)
            return false;
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != 0x5c6150fe || nt->OptionalHeader.SizeOfImage != 0x376f000)
            return false;
        for (const auto &site : sites)
            if (std::memcmp(reinterpret_cast<const void *>(base + site.rva), site.expected, sizeof(site.expected)))
                return false;
        decltype(hooks) pending;
        for (size_t i = 0; i < pending.size(); ++i) {
            auto hook = safetyhook::MidHook::create(reinterpret_cast<void *>(base + sites[i].rva), sites[i].callback);
            if (!hook)
                return false;
            pending[i] = std::move(*hook);
        }
        hooks = std::move(pending);
        return true;
    }
}

void InstallWeaponSwapFix() {
    if (install())
        log::get()->info("Weapons: enabled magazine loss fix");
    else
        log::get()->warn("Weapons: unsupported build or hook failure, keeping original weapon swaps");
}
