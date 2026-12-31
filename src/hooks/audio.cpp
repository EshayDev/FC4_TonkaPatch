#include "hooks/audio.hpp"
#include "game/addresses.hpp"
#include "logger.hpp"
#include <safetyhook/mid_hook.hpp>
#include <utility>

namespace {
    safetyhook::MidHook updateHook, resetHook;

    // FC4 ignores obstruction changes <= 0.1, including the last step back
    // to zero. Only raise the comparison operand, not the value on the stack
    // that the engine stores when it marks the emitter dirty.
    void finishReset(safetyhook::Context &ctx) {
        auto &delta = ctx.xmm0.f32[0];
        if (delta > 0.0f && delta <= 0.1f)
            delta = 1.0f;
    }

    void finishTransition(safetyhook::Context &ctx) {
        if (ctx.xmm2.f32[0] == 0.0f)
            finishReset(ctx);
    }

    bool install() {
        const auto &sites = game::addresses();
        if (!sites.audioUpdate || !sites.audioReset)
            return false;
        auto transition = safetyhook::MidHook::create(sites.audioUpdate, finishTransition);
        if (!transition)
            return false;
        auto clear = safetyhook::MidHook::create(sites.audioReset, finishReset);
        if (!clear)
            return false;
        updateHook = std::move(*transition);
        resetHook  = std::move(*clear);
        return true;
    }
}

void InstallAudioFix() {
    if (install())
        log::get()->info("Audio: enabled muffled sound fix");
    else
        log::get()->warn("Audio: unsupported build or hook failure, keeping original obstruction handling");
}
