#include "hooks/window_management.hpp"
#include "game/addresses.hpp"
#include "logger.hpp"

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

    void install(safetyhook::MidHook &hook, BYTE *site, safetyhook::MidHookFn callback, const char *name) {
        if (site) {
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
    if (!shortcuts && !taskbar && !freeCursor)
        return;
    const auto &sites = game::addresses();
    if (shortcuts)
        install(keyboard, sites.keyboard, allowShortcuts, "WindowsShortcuts");
    if (taskbar)
        install(splash, sites.splash, skipSplashButton, "FixTaskbar");
    if (freeCursor && sites.clip && sites.mapSample && sites.mapPan) {
        install(clip, sites.clip, rememberClip, "FreeMenuCursor");
        if (clip.enabled()) {
            install(mapSample, sites.mapSample, sampleMap, "WorldMapSample");
            if (mapSample.enabled())
                install(mapPan, sites.mapPan, panMap, "WorldMapPan");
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
