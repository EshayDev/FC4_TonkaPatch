#pragma once

#include <mutex>
#include <utility>

#include <safetyhook/inline_hook.hpp>

#include "logger.hpp"

namespace graphics {
    template<auto detour>
    bool Hook(void *target, decltype(detour) &original, const char *name) {
        static std::mutex             mutex;
        static safetyhook::InlineHook hook;
        static void                  *installed = nullptr;
        const std::lock_guard         guard(mutex);
        if (installed) {
            if (installed != target)
                log::get()->warn("Graphics: unexpected second {} target", name);
            return installed == target;
        }
        auto result = safetyhook::InlineHook::create(target,
                                                     reinterpret_cast<void *>(detour),
                                                     safetyhook::InlineHook::StartDisabled);
        if (!result) {
            log::get()->error("Graphics: failed to create {} hook", name);
            return false;
        }
        // Publish the trampoline before another thread can enter the detour.
        hook     = std::move(*result);
        original = hook.original<decltype(detour)>();
        if (!hook.enable()) {
            hook.reset();
            original = nullptr;
            log::get()->error("Graphics: failed to enable {} hook", name);
            return false;
        }
        installed = target;
        log::get()->debug("Graphics: hooked {} ({})", name, target);
        return true;
    }
} // namespace graphics
