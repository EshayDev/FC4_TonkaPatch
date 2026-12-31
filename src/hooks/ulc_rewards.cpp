#include "hooks/ulc_rewards.hpp"
#include "game/addresses.hpp"
#include "logger.hpp"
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
        auto *site = game::addresses().rewards;
        if (!site)
            return false;
        auto hook = safetyhook::MidHook::create(site, grantRewards);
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
