#include "hooks/window_management.hpp"
#include "logger.hpp"

#include <cstring>
#include <atomic>
#include <mutex>
#include <safetyhook/mid_hook.hpp>

namespace {
    safetyhook::MidHook keyboard, splash, clip;
    safetyhook::MidHook mapSample, mapPan;
    std::atomic<HWND> focusedWindow;
    std::atomic<bool> resetMap {true};
    std::mutex captureLock;
    RECT gameClip {};
    bool menuVisible;

    // WorldMapInputListener reads Fire's client-space X/Y into R8D/R9D
    // before subtracting the previous sample at +350/+354. Movement outside
    // the window, including the focus click, isn't part of a map drag.
    void sampleMap(safetyhook::Context &ctx) {
        const auto hwnd = focusedWindow.load();
        POINT pt {};
        RECT area {};
        const bool inside = hwnd && GetForegroundWindow() == hwnd && GetCursorPos(&pt) &&
                            ScreenToClient(hwnd, &pt) && GetClientRect(hwnd, &area) &&
                            PtInRect(&area, pt);
        if (!inside)
            resetMap = true;
        if (!resetMap.load())
            return;
        auto &previous = *reinterpret_cast<POINT *>(ctx.rdx + 0x350);
        const POINT next {static_cast<LONG>(ctx.r8), static_cast<LONG>(ctx.r9)};
        previous = next;
        // Fire can still have the last off-window position on the first tick.
        if (inside && PtInRect(&area, next) && resetMap.exchange(false))
            log::get()->debug("FreeMenuCursor: rebased world map drag");
    }

    // A button press can reach the map before the next position sample.
    // Discard the saved movement, not the click or the grab animation.
    void panMap(safetyhook::Context &ctx) {
        if (resetMap.load())
            *reinterpret_cast<POINT *>(ctx.rcx + 0x358) = {};
    }

    void allowShortcuts(safetyhook::Context &ctx) {
        // IDirectInputDevice8::SetCooperativeLevel: remove DISCL_NOWINKEY
        // without changing the foreground/nonexclusive flags.
        ctx.r8 &= ~uintptr_t {0x10};
    }

    void skipSplashButton(safetyhook::Context &ctx) {
        ctx.rcx |= WS_EX_TOOLWINDOW;
    }

    void rememberClip(safetyhook::Context &ctx) {
        // Dunia's only non-null ClipCursor call, including focus reacquisition.
        std::lock_guard lock(captureLock);
        gameClip = *reinterpret_cast<const RECT *>(ctx.rcx);
        if (menuVisible)
            ctx.rcx = 0;
    }

    template<size_t N>
    void install(safetyhook::MidHook &hook, BYTE *site, const BYTE (&expected)[N],
                 safetyhook::MidHookFn callback, const char *name) {
        if (!std::memcmp(site, expected, N)) {
            if (auto result = safetyhook::MidHook::create(site, callback)) {
                hook = std::move(*result);
                log::get()->info("WindowManagement: installed {}", name);
                return;
            }
        }
        log::get()->warn("WindowManagement: {} unavailable", name);
    }
}

void InstallWindowManagement(bool shortcuts, bool taskbar, bool freeCursor) {
    auto base = reinterpret_cast<BYTE *>(GetModuleHandleW(L"FC64.dll"));
    if (!base)
        return;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x5c6150fe || nt->OptionalHeader.SizeOfImage != 0x376f000)
        return;
    if (shortcuts)
        install(keyboard, base + 0x9b8ca, {0x48,0x8b,0xcb,0xff,0x57,0x68,0x48,0x8b,0x7c,0x24,0x38},
                allowShortcuts, "WindowsShortcuts");
    if (taskbar)
        install(splash, base + 0x1a61066, {0x44,0x89,0x5c,0x24,0x20,0xff,0x15,0xa7},
                skipSplashButton, "FixTaskbar");
    if (freeCursor) {
        install(clip, base + 0x98092, {0xff,0x15,0xc8,0xe1,0x54,0x02,0x48,0x83,0xc4,0x30},
                rememberClip, "FreeMenuCursor");
        if (clip.enabled()) {
            install(mapSample, base + 0x1348c06, {0x41,0x8b,0xc0,0x2b,0x82,0x50,0x03,0x00,0x00},
                    sampleMap, "WorldMapSample");
            if (mapSample.enabled())
                install(mapPan, base + 0x1352070, {0x40,0x53,0x48,0x83,0xec,0x50,0x0f,0xb6,0x81,0x5d,0x01,0x00,0x00},
                        panMap, "WorldMapPan");
        }
    }
}

void MapFocusChanged(HWND hwnd, bool active) {
    focusedWindow = active ? hwnd : nullptr;
    resetMap = true;
}

void UpdateMenuCapture(HWND hwnd, bool visible) {
    if (!clip.enabled())
        return;
    std::lock_guard lock(captureLock);
    if (visible == menuVisible)
        return;
    menuVisible = visible;
    if (GetForegroundWindow() != hwnd || IsIconic(hwnd))
        return;
    if (visible) {
        ClipCursor(nullptr);
    } else if (!IsRectEmpty(&gameClip)) {
        RECT client {}, bounds {};
        GetClientRect(hwnd, &client);
        MapWindowPoints(hwnd, nullptr, reinterpret_cast<POINT *>(&client), 2);
        if (IntersectRect(&bounds, &client, &gameClip))
            ClipCursor(&bounds);
    }
}
