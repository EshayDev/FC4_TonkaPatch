#include "hooks/mouse_input.hpp"
#include "game/addresses.hpp"
#include "logger.hpp"
#include <safetyhook/mid_hook.hpp>
#include <utility>

namespace {
    safetyhook::MidHook mouseHook;

    // FC4 1.10 copies MouseAccelerationOn (profile +0x8c) to each input device.
    // Clear only BL at the store. The profile, acceleration amount and sensitivity stay intact.
    void disableAcceleration(safetyhook::Context &ctx) {
        ctx.rbx &= ~0xffULL;
    }

    bool install() {
        auto *site = game::addresses().mouse;
        if (!site)
            return false;
        auto hook = safetyhook::MidHook::create(site, disableAcceleration);
        if (!hook)
            return false;
        mouseHook = std::move(*hook);
        return true;
    }
}

void InstallMouseInput() {
    if (install())
        log::get()->info("MouseInput: disabled game mouse acceleration");
    else
        log::get()->warn("MouseInput: unsupported build or hook failure, keeping game settings");
}
