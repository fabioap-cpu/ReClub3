#include "gpu/mc3/NativeShaders.h"

#include <algorithm>
#include <iterator>
#include <tuple>

namespace gpu {
namespace {

struct NativeAlias {
    std::uint64_t key;
    std::uint32_t slot;
};

struct MaterialBinding {
    std::uint64_t source;
    std::uint32_t profile;
    NativeShader program;
};

struct MaterialPairBinding {
    std::uint64_t pixel;
    std::uint32_t profile;
    std::uint64_t vertex;
    NativeMaterialPair programs;
};

#include <mc3_native_shaders.inc>

template <std::size_t N>
NativeShader FindAlias(const NativeAlias (&aliases)[N], std::uint64_t key) noexcept {
    const auto hit = std::lower_bound(std::begin(aliases), std::end(aliases), key,
                                     [](const NativeAlias& a, std::uint64_t b) { return a.key < b; });
    if (hit == std::end(aliases) || hit->key != key) return {};
    return kNativeSources[hit->slot];
}

}  // namespace

NativeShader FindNativeVertexShader(std::uint64_t vkey) noexcept {
    return FindAlias(kNativeVertexAliases, vkey);
}

NativeShader FindNativePixelShader(std::uint64_t pkey) noexcept {
    return FindAlias(kNativePixelAliases, pkey);
}

NativeShader FindNativeShaderBySource(std::uint64_t source) noexcept {
    const auto hit = std::lower_bound(std::begin(kNativeSources), std::end(kNativeSources), source,
                                     [](const NativeShader& a, std::uint64_t b) { return a.source < b; });
    if (hit == std::end(kNativeSources) || hit->source != source) return {};
    return *hit;
}

NativeShader FindNativeMaterialShader(std::uint64_t ph, std::uint32_t profile) noexcept {
#ifdef MC3_GENERATED_MATERIAL_TABLE
    if (!profile) return {};
    const auto hit = std::lower_bound(std::begin(kNativeMaterials), std::end(kNativeMaterials), ph,
        [profile](const MaterialBinding& row, std::uint64_t source) {
            return row.source < source || (row.source == source && row.profile < profile);
        });
    if (hit != std::end(kNativeMaterials) && hit->source == ph && hit->profile == profile)
        return hit->program;
#else
    (void)ph;
    (void)profile;
#endif
    return {};
}

bool HasNativeMaterialShader(std::uint64_t ph, std::uint32_t profile) noexcept {
    return static_cast<bool>(FindNativeMaterialShader(ph, profile));
}

NativeMaterialPair FindNativeMaterialPair(std::uint64_t vh, std::uint64_t ph,
                                          std::uint32_t profile) noexcept {
#ifdef MC3_GENERATED_MATERIAL_PAIRS
    const auto key = std::tie(ph, profile, vh);
    const auto hit = std::lower_bound(std::begin(kNativeMaterialPairs), std::end(kNativeMaterialPairs), key,
        [](const MaterialPairBinding& row, const auto& wanted) {
            return std::tie(row.pixel, row.profile, row.vertex) < wanted;
        });
    if (hit != std::end(kNativeMaterialPairs) && hit->pixel == ph &&
        hit->profile == profile && hit->vertex == vh)
        return hit->programs;
#else
    (void)vh;
#endif
    return {{}, FindNativeMaterialShader(ph, profile)};
}

}  // namespace gpu
