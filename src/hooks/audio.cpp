#include "hooks/audio.hpp"
#include "logger.hpp"

#include <Windows.h>
#include <cstring>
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
        auto base = reinterpret_cast<unsigned char *>(GetModuleHandleW(L"FC64.dll"));
        if (!base)
            return false;
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != 0x5c6150fe || nt->OptionalHeader.SizeOfImage != 0x376f000)
            return false;

        // COMISS xmm0, [0.1f] / JBE skipWrite in the transition and explicit reset paths.
        constexpr unsigned char update[] = {0x0f, 0x2f, 0x05, 0x99, 0x75, 0x1f, 0x02, 0x76, 0xcd};
        constexpr unsigned char reset[]  = {0x0f, 0x2f, 0x05, 0x24, 0x77, 0x1f, 0x02, 0x76, 0xdb};
        if (std::memcmp(base + 0x4d4c24, update, sizeof(update)) ||
            std::memcmp(base + 0x4d4a99, reset, sizeof(reset)))
            return false;

        auto transition = safetyhook::MidHook::create(base + 0x4d4c24, finishTransition);
        if (!transition)
            return false;
        auto clear = safetyhook::MidHook::create(base + 0x4d4a99, finishReset);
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
