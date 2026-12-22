#include <Windows.h>

#include "init.hpp"

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID) {
    return TRUE;
}

// Ultimate ASI Loader invokes this after loading the plugin and before RunGame.
extern "C" __declspec(dllexport) void InitializeASI() {
    static LONG initialized;
    if (!InterlockedExchange(&initialized, 1)) {
        try {
            init::install();
        } catch (...) {
            OutputDebugStringA("FC4_TonkaPatch initialization failed");
        }
    }
}
