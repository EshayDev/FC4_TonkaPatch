#include "early/system_detection.hpp"

#include <cwchar>

#include <Windows.h>
#include <safetyhook/mid_hook.hpp>
#include <utility>

#include "game/addresses.hpp"
#include "logger.hpp"

// FC64 loads systemdetection64.dll with LoadLibraryW. Return this plugin's
// handle so GetProcAddress resolves the two Gear exports in sysdetect/gear.cpp.
namespace {
    safetyhook::MidHook detectorHook;
    uintptr_t resume;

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
        // Both distributed files have identical mapped sections.
        const DWORD size = GetFileSize(file, nullptr);
        const bool known = (size == 488456 || size == 484056) &&
                           SetFilePointer(file, 0x110, nullptr, FILE_BEGIN) == 0x110 &&
                           ReadFile(file, &nt, sizeof(nt), &read, nullptr) && read == sizeof(nt) &&
                           nt.Signature == IMAGE_NT_SIGNATURE &&
                           nt.FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 &&
                           nt.FileHeader.TimeDateStamp == 0x5153421E &&
                           nt.OptionalHeader.SizeOfImage == 0x80000;
        CloseHandle(file);
        return known;
    }

    void redirect(safetyhook::Context &ctx) {
        // Fall through to the original call on failure. FC64's FreeLibrary
        // balances the reference acquired for each successful request.
        const DWORD error = GetLastError();
        HMODULE self = nullptr;
        if (!GetModuleHandleW(L"systemdetection64.dll") &&
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                               reinterpret_cast<LPCWSTR>(&detectorHook), &self)) {
            ctx.rax = reinterpret_cast<uintptr_t>(self);
            ctx.rip = resume;
            log::get()->debug("SystemDetection: redirected FC64's detector request");
        }
        SetLastError(error);
    }
} // namespace

void InstallSystemDetection() {
    if (GetModuleHandleW(L"systemdetection64.dll") || !known_detector()) {
        log::get()->warn(
            "SystemDetection: detector already loaded or unrecognized; keeping original");
        return;
    }
    if (auto *call = game::addresses().detectorCall) {
        resume = reinterpret_cast<uintptr_t>(call + 6);
        auto hook = safetyhook::MidHook::create(call, redirect);
        if (hook) {
            detectorHook = std::move(*hook);
            log::get()->debug("SystemDetection: hooked detector call");
            return;
        }
    }
    log::get()->warn("SystemDetection: detector call unavailable; keeping original");
}
