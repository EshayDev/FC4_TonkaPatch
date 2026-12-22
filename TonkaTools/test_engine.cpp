#include <Windows.h>

// Loaded in an isolated test process in place of FC64, never in the game.
extern "C" __declspec(dllexport) bool probe(const wchar_t* fat, const char* dat,
                                            DWORD indexSize, DWORD dataSize) {
    WIN32_FIND_DATAA found{};
    auto search = FindFirstFileA(dat, &found);
    if (search == INVALID_HANDLE_VALUE) return false;
    FindClose(search);
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (found.nFileSizeLow != dataSize ||
        GetFileAttributesA(dat) == INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(fat) == INVALID_FILE_ATTRIBUTES ||
        !GetFileAttributesExW(fat, GetFileExInfoStandard, &info) ||
        info.nFileSizeLow != indexSize) return false;
    HANDLE a = CreateFileA(dat, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    HANDLE w = CreateFileW(fat, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    bool ok = a != INVALID_HANDLE_VALUE && w != INVALID_HANDLE_VALUE &&
              GetFileSize(a, nullptr) == dataSize && GetFileSize(w, nullptr) == indexSize;
    if (a != INVALID_HANDLE_VALUE) CloseHandle(a);
    if (w != INVALID_HANDLE_VALUE) CloseHandle(w);
    return ok;
}
