#include "hooks/hardware_cursor.hpp"
#include "hooks/cursor_image.hpp"
#include "hooks/window_management.hpp"
#include "logger.hpp"

#include <CommCtrl.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <safetyhook/mid_hook.hpp>

namespace {
    namespace art = hooks::cursor_image;
    using State = art::State;
    using Context = safetyhook::Context;
    using Frames = std::array<HCURSOR, art::frame_count>;

    std::optional<art::Image> image;
    std::atomic<HWND> window;
    constexpr int hidden = -1;
    std::atomic<int> requested {hidden};
    constexpr UINT refresh = WM_APP + 0x54C;
    constexpr UINT_PTR timer = 0x54434F52;
    constexpr UINT_PTR hideTimer = timer + 1;
    bool pendingHide;

    // Only the window thread touches USER handles and the ShowCursor counter.
    Frames cursors {};
    int width, increments;
    int current = hidden;
    DWORD started;

    void release(Frames &frames) {
        for (auto &cursor : frames) {
            if (cursor)
                DestroyCursor(cursor);
            cursor = nullptr;
        }
    }

    HCURSOR activeCursor() {
        const auto state = static_cast<State>(current);
        const auto index = art::frame(state, GetTickCount() - started);
        return cursors[index];
    }

    bool insideClient(HWND hwnd) {
        POINT point {};
        RECT client {};
        return GetCursorPos(&point) && ScreenToClient(hwnd, &point) &&
               GetClientRect(hwnd, &client) && PtInRect(&client, point);
    }

    bool resize(HWND hwnd) {
        RECT area {};
        if (!GetClientRect(hwnd, &area) || IsRectEmpty(&area))
            return width != 0;
        // The original pointer spans 16 units on Fire's 1280x720 stage.
        const int size = std::clamp(std::min(MulDiv(area.right, 16, 1280),
                                             MulDiv(area.bottom, 16, 720)), 16, 256);
        if (size == width)
            return true;
        Frames next {};
        for (unsigned i = 0; i < next.size(); ++i) {
            next[i] = art::create(*image, size, i);
            if (!next[i]) {
                release(next);
                return width != 0;
            }
        }
        cursors.swap(next);
        width = size;
        if (current != hidden && insideClient(hwnd))
            SetCursor(activeCursor());
        release(next);
        return true;
    }

    void change(HWND hwnd, int next) {
        if (current == next)
            return;
        if (!image) {
            current = next;
            return;
        }
        KillTimer(hwnd, timer);
        if (next == hidden) {
            SetCursor(nullptr);
            while (increments > 0) {
                ShowCursor(FALSE);
                --increments;
            }
        } else {
            started = GetTickCount();
            if (current == hidden) {
                while (increments < 32) {
                    const int count = ShowCursor(TRUE);
                    if (count > 0) {
                        ShowCursor(FALSE);
                        break;
                    }
                    ++increments;
                    if (!count)
                        break;
                }
            }
            if (next != static_cast<int>(State::normal))
                SetTimer(hwnd, timer, 15, nullptr);
        }
        current = next;
        if (next != hidden && insideClient(hwnd))
            SetCursor(activeCursor());
        static unsigned seen = 0;
        if (!(seen & (1u << (next + 1)))) {
            seen |= 1u << (next + 1);
            constexpr const char *names[] = {"hidden", "normal", "grab", "wait"};
            log::get()->debug("HardwareCursor: {}", names[next + 1]);
        }
    }

    LRESULT CALLBACK process(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
        if (msg == WM_ACTIVATEAPP || msg == WM_SETFOCUS || msg == WM_KILLFOCUS)
            MapFocusChanged(hwnd, msg == WM_SETFOCUS || (msg == WM_ACTIVATEAPP && wp));
        if (msg == WM_NCDESTROY) {
            KillTimer(hwnd, hideTimer);
            pendingHide = false;
            window = nullptr;
            requested = hidden;
            UpdateMenuCapture(hwnd, false);
            change(hwnd, hidden);
            release(cursors);
            width = 0;
            RemoveWindowSubclass(hwnd, process, id);
        } else if (msg == refresh || msg == WM_ACTIVATEAPP || (msg == WM_TIMER && wp == hideTimer)) {
            const int wanted = requested.load();
            if (msg == WM_TIMER && !pendingHide)
                return 0;
            // Leaving the client also hides Fire's software cursor. This is
            // not a return to gameplay. Re-clipping here warps the pointer
            // back onto the edge and triggers another show/hide cycle.
            if (msg == WM_TIMER && wanted == hidden && GetForegroundWindow() == hwnd &&
                !insideClient(hwnd))
                return 0;
            if (pendingHide) {
                KillTimer(hwnd, hideTimer);
                pendingHide = false;
            }
            // Fire alternates hide/show on adjacent menu frames. Wait for a
            // sustained hide before restoring gameplay capture or hiding the
            // pointer. A show or focus change cancels the pending transition.
            if (msg == refresh && wanted == hidden && current != hidden &&
                SetTimer(hwnd, hideTimer, 60, nullptr)) {
                pendingHide = true;
                return 0;
            }
            UpdateMenuCapture(hwnd, wanted != hidden);
            change(hwnd, GetForegroundWindow() == hwnd && (msg != WM_ACTIVATEAPP || wp) ? wanted : hidden);
            if (msg != WM_ACTIVATEAPP)
                return 0;
        } else if (image && msg == WM_SIZE && wp != SIZE_MINIMIZED) {
            resize(hwnd);
        } else if (image && msg == WM_SETCURSOR && LOWORD(lp) == HTCLIENT && current != hidden) {
            SetCursor(activeCursor());
            return TRUE;
        } else if (image && msg == WM_TIMER && wp == timer) {
            if (current != hidden && GetForegroundWindow() == hwnd) {
                if (insideClient(hwnd))
                    SetCursor(activeCursor());
                if (current == static_cast<int>(State::grab) && GetTickCount() - started >= 150)
                    KillTimer(hwnd, timer);
            }
            return 0;
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    // Immediately after Dunia creates the game window and sets its display count.
    void attach(Context &ctx) {
        const auto hwnd = reinterpret_cast<HWND>(ctx.rbx);
        if (!hwnd || window.load())
            return;
        if (image && !resize(hwnd))
            image.reset();
        if (SetWindowSubclass(hwnd, process, timer, 0)) {
            window = hwnd;
            MapFocusChanged(hwnd, GetForegroundWindow() == hwnd);
            if (image)
                log::get()->info("HardwareCursor: attached, {}px, {} frames", width, cursors.size());
        } else {
            release(cursors);
            width = 0;
        }
    }

    bool request(int state) {
        const auto hwnd = window.load();
        if (!hwnd)
            return false;
        if (requested.exchange(state) == state || PostMessageW(hwnd, refresh, 0, 0))
            return true;
        requested = hidden;
        return false;
    }

    // Keep CFireMouseCursor's logical visibility (+18h) and timeline intact.
    // Override only the argument passed to the Fire clip's visibility setter.
    void visibility(Context &ctx) {
        if (request((ctx.rdx & 0xff) ? 0 : hidden) && image)
            ctx.rdx = 0;
    }
    void clipReady(Context &ctx) {
        const auto state = *reinterpret_cast<const unsigned *>(ctx.rbx + 0x1c);
        if (state <= 2 && request(ctx.r8 ? static_cast<int>(state) : hidden) && image)
            ctx.r8 = 0;
    }
    void animation(Context &ctx) {
        const auto state = static_cast<unsigned>(ctx.rdx);
        if (state <= 2 && *reinterpret_cast<const unsigned char *>(ctx.rcx + 0x18))
            request(static_cast<int>(state));
    }
    void detachClip(Context &) { request(hidden); }

    struct Site {
        unsigned rva;
        unsigned char bytes[8];
        safetyhook::MidHookFn callback;
    };
    constexpr Site sites[] = {
        {0x1a60a2b, {0x4c,0x8d,0x5c,0x24,0x70,0x48,0x8b,0xc3}, attach},
        {0x12e11a5, {0x44,0x0f,0xb6,0xc2,0x48,0x8d,0x54,0x24}, visibility},
        {0x12e128c, {0x48,0x8b,0x4b,0x10,0x48,0x8d,0x54,0x24}, clipReady},
        {0x12e11e2, {0x89,0x51,0x1c,0x85,0xd2,0x74,0x40,0xff}, animation},
        {0x12e7f30, {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83}, detachClip},
    };
    using Hooks = std::array<safetyhook::MidHook, std::size(sites)>;
    Hooks hooksInstalled;

    bool install(const std::filesystem::path &dataDirectory, bool useHardware) {
        auto base = reinterpret_cast<const unsigned char *>(GetModuleHandleW(L"FC64.dll"));
        if (!base)
            return false;
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
        if (nt->FileHeader.TimeDateStamp != 0x5c6150fe || nt->OptionalHeader.SizeOfImage != 0x376f000)
            return false;
        for (const auto &site : sites)
            if (std::memcmp(base + site.rva, site.bytes, sizeof(site.bytes)))
                return false;
        if (useHardware) {
            image = art::load(dataDirectory);
            if (!image)
                log::get()->warn("HardwareCursor: missing artwork, keeping software cursor");
        }
        Hooks pending;
        for (size_t i = 0; i < pending.size(); ++i) {
            const auto &site = sites[i];
            auto hook = safetyhook::MidHook::create(const_cast<unsigned char *>(base + site.rva), site.callback);
            if (!hook)
                return false;
            pending[i] = std::move(*hook);
        }
        hooksInstalled = std::move(pending);
        return true;
    }
}

void InstallHardwareCursor(const std::filesystem::path &dataDirectory, bool useHardware) {
    if (install(dataDirectory, useHardware))
        log::get()->info("HardwareCursor: hooked Fire UI");
    else
        log::get()->warn("HardwareCursor: unsupported build or missing resources, keeping software cursor");
}
