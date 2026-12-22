#pragma once
#include <Windows.h>
#include <cstring>
#include <span>

namespace tonka {
// Golden Path FOV Scaler uses two fixed property aliases in FC4 1.10.
// Verify both before changing either. No pack-supplied addresses or bytes.
inline bool enableFov(std::span<BYTE> image) {
    auto base = image.data();
    constexpr char speed[] = "FOVAngleAtMinSpeed";
    constexpr char scale[] = "FOVScaleFactor";
    if (image.size() < 0x27f4088 + sizeof(speed)) return false;
    auto a = base + 0x27f4088;
    auto b = base + 0x26d1248;
    if (std::memcmp(a,speed,sizeof(speed)) || std::memcmp(b,scale,sizeof(scale))) return false;
    DWORD oldA{}, oldB{}, unused{};
    if (!VirtualProtect(a,sizeof(speed),PAGE_READWRITE,&oldA)) return false;
    bool ok = VirtualProtect(b,sizeof(scale),PAGE_READWRITE,&oldB) != FALSE;
    if (ok) {
        std::memcpy(a,"FOVAngleAtMaxSpeed",sizeof(speed));
        *b = 'X';
        VirtualProtect(b,sizeof(scale),oldB,&unused);
    }
    VirtualProtect(a,sizeof(speed),oldA,&unused);
    return ok;
}
} // namespace tonka
