#include "early/skip_intro.hpp"

#include <string>

#include <Windows.h>

#include "logger.hpp"

namespace {
    using RunGame = bool (*)(HINSTANCE, const char *);
    RunGame runGame;
    bool    launch(HINSTANCE instance, const char *arguments) {
        // Only Dunia should see this switch, not the launcher or other plugins.
        std::string options = arguments ? arguments : "";
        if ((" " + options + " ").find(" -skipintro ") == std::string::npos)
            options += " -skipintro";
        log::get()->info("SkipIntro: calling RunGame with -skipintro");
        return runGame(instance, options.c_str());
    }

    bool installIntro() {
        // Replace the launcher's imported function pointer, not FC64's entry code.
        auto base = reinterpret_cast<BYTE *>(GetModuleHandleW(nullptr));
        auto nt   = reinterpret_cast<IMAGE_NT_HEADERS *>(
            base + reinterpret_cast<IMAGE_DOS_HEADER *>(base)->e_lfanew);
        const auto &imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!imports.VirtualAddress)
            return false;
        auto module = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base + imports.VirtualAddress);
        for (; module->Name; ++module) {
            if (_stricmp(reinterpret_cast<char *>(base + module->Name), "FC64.dll") ||
                !module->OriginalFirstThunk)
                continue;
            auto names = reinterpret_cast<IMAGE_THUNK_DATA *>(base + module->OriginalFirstThunk);
            auto slots = reinterpret_cast<IMAGE_THUNK_DATA *>(base + module->FirstThunk);
            for (; names->u1.AddressOfData; ++names, ++slots) {
                if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                    continue;
                auto entry =
                    reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base + names->u1.AddressOfData);
                if (strcmp(entry->Name, "?RunGame@@YA_NPEAUHINSTANCE__@@PEBD@Z"))
                    continue;
                auto &slot = slots->u1.Function;
                DWORD old;
                if (!VirtualProtect(&slot, sizeof(slot), PAGE_READWRITE, &old))
                    return false;
                runGame = reinterpret_cast<RunGame>(slot);
                slot    = reinterpret_cast<ULONG_PTR>(&launch);
                VirtualProtect(&slot, sizeof(slot), old, &old);
                return true;
            }
        }
        return false;
    }
} // namespace

void InstallSkipIntro() {
    if (installIntro())
        log::get()->debug("SkipIntro: hooked RunGame import");
    else
        log::get()->warn("SkipIntro: RunGame import unavailable");
}
