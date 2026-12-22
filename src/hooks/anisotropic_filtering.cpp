#include "anisotropic_filtering.hpp"

#include <d3d11.h>
#include <intrin.h>

#include "graphics_hook.hpp"

namespace {
    using CreateSampler = HRESULT(STDMETHODCALLTYPE *)(ID3D11Device *,
                                                       const D3D11_SAMPLER_DESC *,
                                                       ID3D11SamplerState **);
    CreateSampler                originalSampler;
    decltype(&D3D11CreateDevice) originalDevice;

    bool FromGame(void *address) {
        HMODULE caller = nullptr;
        return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                      GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                  reinterpret_cast<LPCWSTR>(address),
                                  &caller) &&
               caller == GetModuleHandleW(L"FC64.dll");
    }

    bool NeedsFiltering(const D3D11_SAMPLER_DESC &desc) {
        // Clamped atlases can bleed across tiles with a wider sampling footprint.
        const auto repeats = [](D3D11_TEXTURE_ADDRESS_MODE mode) {
            return mode == D3D11_TEXTURE_ADDRESS_WRAP || mode == D3D11_TEXTURE_ADDRESS_MIRROR;
        };
        return repeats(desc.AddressU) && repeats(desc.AddressV) && desc.MaxLOD >= 1 &&
               desc.MinLOD < desc.MaxLOD &&
               (desc.Filter == D3D11_FILTER_MIN_MAG_MIP_LINEAR ||
                (desc.Filter == D3D11_FILTER_ANISOTROPIC &&
                 desc.MaxAnisotropy < D3D11_REQ_MAXANISOTROPY));
    }

    HRESULT STDMETHODCALLTYPE SamplerHook(ID3D11Device             *device,
                                          const D3D11_SAMPLER_DESC *desc,
                                          ID3D11SamplerState      **out) {
        if (desc && out && NeedsFiltering(*desc) && FromGame(_ReturnAddress())) {
            auto upgraded          = *desc;
            upgraded.Filter        = D3D11_FILTER_ANISOTROPIC;
            upgraded.MaxAnisotropy = D3D11_REQ_MAXANISOTROPY;
            const HRESULT hr       = originalSampler(device, &upgraded, out);
            if (SUCCEEDED(hr)) {
                static std::once_flag first;
                std::call_once(first, [] {
                    log::get()->info("AnisotropicFiltering: created first 16x sampler");
                });
                return hr;
            }
            log::get()->warn("AnisotropicFiltering: 16x failed (0x{:08X}), retrying original",
                             static_cast<DWORD>(hr));
        }
        return originalSampler(device, desc, out);
    }

    HRESULT WINAPI DeviceHook(IDXGIAdapter            *adapter,
                              D3D_DRIVER_TYPE          type,
                              HMODULE                  software,
                              UINT                     flags,
                              const D3D_FEATURE_LEVEL *levels,
                              UINT                     count,
                              UINT                     sdk,
                              ID3D11Device           **device,
                              D3D_FEATURE_LEVEL       *level,
                              ID3D11DeviceContext    **context) {
        const auto hr = originalDevice(
            adapter, type, software, flags, levels, count, sdk, device, level, context);
        if (SUCCEEDED(hr) && device && *device && FromGame(_ReturnAddress())) {
            auto **table = *reinterpret_cast<void ***>(*device);
            if (!graphics::Hook<SamplerHook>(table[23], originalSampler, "CreateSamplerState"))
                log::get()->warn("AnisotropicFiltering: sampler hook unavailable");
        }
        return hr;
    }
} // namespace

void InstallAnisotropicFiltering() {
    const auto module = LoadLibraryW(L"d3d11.dll");
    auto *target = module ? reinterpret_cast<void *>(GetProcAddress(module, "D3D11CreateDevice"))
                          : nullptr;
    if (!target || !graphics::Hook<DeviceHook>(target, originalDevice, "D3D11CreateDevice"))
        log::get()->warn("AnisotropicFiltering: leaving game filtering unchanged");
}
