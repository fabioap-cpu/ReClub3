#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "app/mc3.h"
#include "gpu/shaders.h"
#include "gpu/state.h"

namespace gpu {

// All four stages survive a draw, including disabled ones used by the
// descriptor cache. Quality is captured with the title state. The final SRV
// determines the real mip count and the depth-comparison mode later.
struct NativeSamplers {
    struct Entry {
        float bias, minimumLod;
        uint32_t borderArgb;
        uint8_t filter, anisotropy;
        uint8_t addressU : 4;
        uint8_t addressV : 4;
        uint8_t addressW : 4;
        uint8_t wrapU : 1;
        uint8_t wrapV : 1;
        uint8_t transformed : 1;
        uint8_t mipmapped : 1;
    };
    enum class Quality : uint8_t { Low, Normal, Sharp };
    std::array<Entry, 4> stages{};
    uint8_t comparison = D3D12_COMPARISON_FUNC_ALWAYS;
    Quality quality = Quality::Normal;
    bool wraps = false;
};
static_assert(sizeof(NativeSamplers::Entry) == 16);
static_assert(sizeof(NativeSamplers) == 68);
static_assert(std::is_trivially_copyable_v<NativeSamplers>);

inline NativeSamplers CaptureNativeSamplers(const State& s) {
    constexpr uint32_t wrap = 1, linear = 2, anisotropic = 3;
    auto mode = [](uint32_t address) -> uint8_t {
        switch (address) {
            case 2: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
            case 3: case 5: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            case 4: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
            default: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        }
    };
    NativeSamplers result;
    const auto quality = mc3::texture;
    if (quality == 0) result.quality = NativeSamplers::Quality::Low;
    if (quality == 2) result.quality = NativeSamplers::Quality::Sharp;
    const auto compare = s.rs[kRsShadowFunc];
    if (compare >= 0x200 && compare <= 0x207) result.comparison = uint8_t(compare - 0x200 + 1);

    for (size_t i = 0; i < result.stages.size(); ++i) {
        const auto& t = s.tss[i];
        auto& e = result.stages[i];
        const auto minify = t[kTssMinFilter];
        const auto magnify = t[kTssMagFilter];
        const auto mip = t[kTssMipFilter];
        const auto minFilter = minify >= linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        const auto magFilter = magnify >= linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        const auto mipFilter = mip == linear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        e.filter = uint8_t(minFilter << 4 | magFilter << 2 | mipFilter);
        e.anisotropy = minify == anisotropic || magnify == anisotropic
                           ? uint8_t(std::clamp(t[kTssMaxAnisotropy], 1u, 16u)) : 1;
        e.mipmapped = mip != 0;
        e.bias = std::clamp(std::bit_cast<float>(t[kTssMipLodBias]), D3D12_MIP_LOD_BIAS_MIN, D3D12_MIP_LOD_BIAS_MAX);
        e.minimumLod = float(t[kTssMaxMipLevel]);
        e.borderArgb = t[kTssBorderColor];

        e.addressU = mode(t[kTssAddressU]);
        e.addressV = mode(t[kTssAddressV]);
        e.addressW = mode(t[kTssAddressW]);
        // Unknown modes default to wrap but only explicit wrap is eligible
        // for the HUD edge correction when the geometry covers the unit UVs.
        e.wrapU = t[kTssAddressU] == wrap;
        e.wrapV = t[kTssAddressV] == wrap;
        e.transformed = ((t[kTssTexCoordIndex] >> 16) & 7) || (t[kTssTextureTransformFlags] & 7);
        result.wraps |= e.wrapU || e.wrapV;
    }
    return result;
}

inline bool AnyStageWraps(const NativeSamplers& samplers) { return samplers.wraps; }

// Equivalent to SpriteStageZero when the packet was captured before the
// remap. The other three disabled stages keep their filtering and addressing.
inline void RemapSpriteSamplers(NativeSamplers& samplers) {
    samplers.stages[0] = samplers.stages[3];
    samplers.wraps = false;
    for (const auto& e : samplers.stages) samplers.wraps |= e.wrapU || e.wrapV;
}

inline D3D12_SAMPLER_DESC ResolveNativeSampler(const NativeSamplers& samplers, int stage, const TexInfo& tex,
                                               uint32_t mipLevels, bool clamp, bool fixed, uint32_t aniso) {
    const auto& e = samplers.stages[size_t(stage)];
    D3D12_SAMPLER_DESC sd{};
    sd.Filter = D3D12_FILTER(e.filter);
    const bool linearMin = D3D12_DECODE_MIN_FILTER(sd.Filter) == D3D12_FILTER_TYPE_LINEAR;
    const bool linearMag = D3D12_DECODE_MAG_FILTER(sd.Filter) == D3D12_FILTER_TYPE_LINEAR;
    const bool hasMips = e.mipmapped && mipLevels > 1 && !tex.shadow;
    const auto samples = aniso && linearMin && hasMips ? aniso : uint32_t(e.anisotropy);
    if (samples > 1) {
        sd.Filter = D3D12_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = std::min(samples, 16u);
    }

    if (fixed && e.transformed) clamp = false;
    sd.AddressU = clamp && e.wrapU ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE(e.addressU);
    sd.AddressV = clamp && e.wrapV ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE(e.addressV);
    sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE(e.addressW);
    sd.MipLODBias = e.bias;
    sd.MinLOD = e.minimumLod;
    if (hasMips) {
        if (samplers.quality == NativeSamplers::Quality::Low) sd.MinLOD = std::max(sd.MinLOD, 1.f);
        if (samplers.quality == NativeSamplers::Quality::Sharp)
            sd.MipLODBias = std::max(-16.f, sd.MipLODBias - .5f);
    }
    sd.MaxLOD = e.mipmapped ? D3D12_FLOAT32_MAX : sd.MinLOD;
    sd.BorderColor[0] = ((e.borderArgb >> 16) & 255) / 255.0f;
    sd.BorderColor[1] = ((e.borderArgb >> 8) & 255) / 255.0f;
    sd.BorderColor[2] = (e.borderArgb & 255) / 255.0f;
    sd.BorderColor[3] = (e.borderArgb >> 24) / 255.0f;
    if (tex.shadow) {
        // The backend already reverses depth. Keep the comparison order.
        sd.Filter = linearMin || linearMag ? D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT
                                           : D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        sd.ComparisonFunc = D3D12_COMPARISON_FUNC(samplers.comparison);
        sd.MaxAnisotropy = 0;
    }
    return sd;
}

} // namespace gpu
