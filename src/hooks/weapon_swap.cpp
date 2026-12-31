#include "hooks/weapon_swap.hpp"
#include "game/addresses.hpp"
#include "logger.hpp"

#include <Windows.h>
#include <array>
#include <cstdint>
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
            ctx.rip = reinterpret_cast<uintptr_t>(game::addresses().emptyPickup);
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
            ctx.rip = reinterpret_cast<uintptr_t>(game::addresses().capacityExit);
    }

    void endPickup(Context &ctx) {
        if (restoring.state == ctx.rdi)
            restoring = {};
    }

    struct Site {
        unsigned char *game::Addresses::*address;
        safetyhook::MidHookFn callback;
    };
    constexpr Site sites[] = {
        {&game::Addresses::resetPickup, resetPickup},
        {&game::Addresses::rememberDrop, rememberDrop},
        {&game::Addresses::autoLoot, autoLoot},
        {&game::Addresses::beginPickup, beginPickup},
        {&game::Addresses::checkCapacity, checkCapacity},
        {&game::Addresses::endPickup, endPickup},
    };
    std::array<safetyhook::MidHook, std::size(sites)> hooks;

    bool install() {
        const auto &addresses = game::addresses();
        if (!addresses.emptyPickup || !addresses.capacityExit)
            return false;
        for (const auto &site : sites)
            if (!(addresses.*site.address))
                return false;
        decltype(hooks) pending;
        for (size_t i = 0; i < pending.size(); ++i) {
            const auto &site = sites[i];
            auto hook = safetyhook::MidHook::create(addresses.*site.address, site.callback);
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
