// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Which API a non-DX12 swapchain's device was made with, for winmm.dll (overlay.cpp) and gyro4all.dll (panel_main.cpp).
// A panel drawn with the other API doesn't show.
#include <d3d10_1.h>
#include <d3d11.h>
#include <dxgi.h>

namespace gyro4all {

// Answering for an interface isn't enough: Windows' D3D10 devices answer for ID3D11Device too (Call of Juarez DX10), and
// a D3D11 device answers for ID3D10Device once anything in the process asked it for a D3D10 context state (Mafia II:
// Definitive Edition). A device made by D3D10 never has a feature level above 10_1.
constexpr int dxgi_api_of(bool d3d10, bool d3d11, D3D_FEATURE_LEVEL level) {
    if (d3d10 && !(d3d11 && level >= D3D_FEATURE_LEVEL_11_0)) return 10;
    return d3d11 ? 11 : 0;
}
static_assert(dxgi_api_of(true, true, D3D_FEATURE_LEVEL_10_1) == 10);   // D3D10
static_assert(dxgi_api_of(true, true, D3D_FEATURE_LEVEL_11_0) == 11);   // D3D11 with a D3D10 context state
static_assert(dxgi_api_of(false, true, D3D_FEATURE_LEVEL_10_0) == 11);  // D3D11 on level 10 hardware
static_assert(dxgi_api_of(false, false, D3D_FEATURE_LEVEL_11_0) == 0);

// 11, 10, or 0 = neither.
inline int dxgi_api(IDXGISwapChain* sc) {
    ID3D10Device* d3d10 = nullptr;
    ID3D11Device* d3d11 = nullptr;
    const bool is10 = SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&d3d10)));
    const bool is11 = SUCCEEDED(sc->GetDevice(IID_PPV_ARGS(&d3d11)));
    const int api = dxgi_api_of(is10, is11, is11 ? d3d11->GetFeatureLevel() : D3D_FEATURE_LEVEL_10_0);
    if (d3d11) d3d11->Release();
    if (d3d10) d3d10->Release();
    return api;
}

// For the log; nullptr = neither.
inline const char* dxgi_api_name(IDXGISwapChain* sc) {
    const int api = dxgi_api(sc);
    return api == 11 ? "D3D11" : api == 10 ? "D3D10" : nullptr;
}

}  // namespace gyro4all
