#include "early/system_detection.hpp"

#include <cwchar>

#include <intrin.h>
#include <string_view>

#include "logger.hpp"

#include "early/api_hook.hpp"

// FC64 loads systemdetection64.dll with LoadLibraryW. Return this plugin's
// handle so GetProcAddress resolves the two Gear exports in sysdetect/gear.cpp.
namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wexit-time-destructors"
#pragma clang diagnostic ignored "-Wglobal-constructors"
    safetyhook::InlineHook g_load_a;
    safetyhook::InlineHook g_load_w;
#pragma clang diagnostic pop

    // Build guard, not a trust check. Read the adjacent detector's PE header
    // without running its loader, constructors or graphics dependencies.
    bool known_detector() {
        wchar_t     path[MAX_PATH];
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (!length || length >= MAX_PATH) {
            return false;
        }
        auto *leaf = wcsrchr(path, L'\\');
        if (!leaf || wcscpy_s(leaf + 1, MAX_PATH - (leaf + 1 - path), L"systemdetection64.dll")) {
            return false;
        }
        const HANDLE file = CreateFileW(path,
                                        GENERIC_READ,
                                        FILE_SHARE_READ,
                                        nullptr,
                                        OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL,
                                        nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            return false;
        }
        IMAGE_NT_HEADERS64 nt {};
        DWORD              read = 0;
        const bool known = GetFileSize(file, nullptr) == 488456 &&
                           SetFilePointer(file, 0x110, nullptr, FILE_BEGIN) == 0x110 &&
                           ReadFile(file, &nt, sizeof(nt), &read, nullptr) && read == sizeof(nt) &&
                           nt.Signature == IMAGE_NT_SIGNATURE &&
                           nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
                           nt.FileHeader.TimeDateStamp == 0x5153421E &&
                           nt.OptionalHeader.SizeOfImage == 0x80000;
        CloseHandle(file);
        return known;
    }

    template<class Char>
    HMODULE redirect(const Char *path, const void *caller) {
        if (!path) {
            return nullptr;
        }
        std::basic_string_view<Char> name(path);
        constexpr Char               separators[] = {'\\', '/', 0};
        name.remove_prefix(name.find_last_of(separators) + 1);
        constexpr std::string_view target = "systemdetection64.dll";
        if (name.size() != target.size() && name.size() != target.size() - 4) {
            return nullptr;
        }
        for (size_t i = 0; i < name.size(); ++i) {
            auto c = name[i];
            if (c >= 'A' && c <= 'Z') {
                c += 'a' - 'A';
            }
            if (c != target[i]) {
                return nullptr;
            }
        }
        MEMORY_BASIC_INFORMATION region {};
        if (!VirtualQuery(caller, &region, sizeof(region)) ||
            region.AllocationBase != GetModuleHandleW(L"FC64.dll")) {
            return nullptr;
        }
        // Take a reference for each successful load to balance FreeLibrary.
        HMODULE self = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                                reinterpret_cast<LPCWSTR>(&g_load_a),
                                &self)) {
            return nullptr;
        }
        const auto error = GetLastError();
        log::get()->debug("SystemDetection: redirected FC64's LoadLibrary{}",
                          sizeof(Char) == 1 ? "A" : "W");
        SetLastError(error);
        return self;
    }

    HMODULE WINAPI load_a(LPCSTR path) {
        if (auto self = redirect(path, _ReturnAddress())) {
            return self;
        }
        // Both hooks stay installed. Avoid holding a mutex across the loader lock.
        return g_load_a.unsafe_call<HMODULE>(path);
    }

    HMODULE WINAPI load_w(LPCWSTR path) {
        if (auto self = redirect(path, _ReturnAddress())) {
            return self;
        }
        return g_load_w.unsafe_call<HMODULE>(path);
    }

    void install(safetyhook::InlineHook &slot, const char *name, void *hook) {
        const bool armed = early::detail::arm(slot, name, hook);
        if (armed)
            log::get()->debug("SystemDetection: hooked {}", name);
        else
            log::get()->warn("SystemDetection: {} hook unavailable", name);
    }
} // namespace

void InstallSystemDetection() {
    if (GetModuleHandleW(L"systemdetection64.dll") || !known_detector()) {
        log::get()->warn(
            "SystemDetection: detector already loaded or unrecognized; keeping original");
        return;
    }
    install(g_load_w, "LoadLibraryW", reinterpret_cast<void *>(&load_w));
    install(g_load_a, "LoadLibraryA", reinterpret_cast<void *>(&load_a));
}
