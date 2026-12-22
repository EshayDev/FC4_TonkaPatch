#include "hooks/mouse_input.hpp"
#include "logger.hpp"

#include <Windows.h>
#include <cstring>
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
        auto base = reinterpret_cast<unsigned char *>(GetModuleHandleW(L"FC64.dll"));
        if (!base)
            return false;
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != 0x5c6150fe || nt->OptionalHeader.SizeOfImage != 0x376f000)
            return false;

        constexpr unsigned char expected[] = {
            0x83, 0xbd, 0x8c, 0x00, 0x00, 0x00, 0x00, // cmp dword ptr [rbp+8Ch], 0
            0x0f, 0x95, 0xc3,                         // setne bl
            0xff, 0x52, 0x08,                         // call [rdx+8]
            0x48, 0x8b, 0xce,                         // mov rcx, rsi
            0x88, 0x98, 0x40, 0x01, 0x00, 0x00,       // mov [rax+140h], bl
        };
        if (std::memcmp(base + 0xdea0c5, expected, sizeof(expected)))
            return false;
        auto hook = safetyhook::MidHook::create(base + 0xdea0d5, disableAcceleration);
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
