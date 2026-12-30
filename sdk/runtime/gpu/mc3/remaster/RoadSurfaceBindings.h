#pragma once
#include "gpu/mc3/remaster/RoadAssets.h"

namespace gpu::mc3pc {
// These five bindings occur on s_inst_fwy_turn_01x and its off-ramp
// in the San Diego material banks. They are continuous carriageway.
constexpr bool IsSanDiegoFreeway(std::uint64_t image) noexcept {
    switch (image) {
        case 0x12A6228EB66D37C3ull:
        case 0x63E058704DC666D3ull:
        case 0x77811A1CD7DC9298ull:
        case 0x7BFEC91B1D978F33ull:
        case 0xD7F12FC2086FE8E8ull:
            return true;
        default: return false;
    }
}
// Verified brick and paver pages. The sign of the edge contrast is
// part of the material because clay can be darker or lighter than mortar.
constexpr unsigned BrickPaving(std::uint64_t image) noexcept {
    switch (image) {
        case 0xBD160EAC67A250F5ull:
        case 0x268BFDD436C6856Bull:
            return 1; // light mortar
        case 0x861F8567FD6927DDull:
            return 3; // dark joints on interlocking pavers
        default: return 0;
    }
}

// Only reviewed source pages receive dedicated baked maps. The material
// pipeline has already checked the complete draw signature.
constexpr unsigned SurfaceBakeKind(std::uint64_t image) noexcept {
    switch (image) {
        case 0x0847E5799090F7B3ull: return 4; // Marked asphalt.
        case 0x6E8A80C9116F3970ull: return 5; // Cracked concrete slabs.
        case 0xBA31C683E1F6DAF4ull: return 6; // Stucco.
        default: return BrickPaving(image);
    }
}

// Reviewed road draws from the Atlanta and Detroit material captures.
// Check both bound images because the base may be reused by another pass.
constexpr RoadAsset MatchAdditionalRoad(std::uint64_t image, std::uint64_t detail,
                                        std::uint64_t vertex, std::uint64_t pixel) noexcept {
    constexpr auto projected = 0x999DB1D170176611ull;
    constexpr auto projectedDualUv = 0xB0BA4DC14BB73F53ull;
    constexpr auto bitumenDetail = 0x5ED8129AA444A63Bull;
    constexpr auto stoneDetail = 0x5F4FA3A3CF1D9F6Full;
    if ((IsSanDiegoFreeway(image) || BrickPaving(image)) && !detail && pixel == 0x66F7798ACE2786B6ull &&
        (vertex == 0x9C363A605C7F4AA1ull || vertex == 0x9D767D58FCC3E03Cull))
        return IsSanDiegoFreeway(image) ? RoadAsset::Asphalt : RoadAsset::Pavement;
    if (pixel != 0xD02E5AE370EB0F51ull || (vertex != projected && vertex != projectedDualUv))
        return RoadAsset::None;
    if (IsSanDiegoFreeway(image) && detail == stoneDetail) return RoadAsset::Asphalt;
    if (detail == bitumenDetail) {
        if (LookupRoadAsset(image) == RoadAsset::Asphalt) return RoadAsset::Asphalt;
        switch (image) {
        case 0x5C9EE947625F3EDDull:
        case 0x68E2597E0373C855ull:
        case 0x171A79A1E6DA0A66ull:
        case 0xA8EC8015F0239BF8ull:
        case 0x774BDD4C9EDF8652ull:
            return RoadAsset::Asphalt;
        case 0x8910C1C7CB628459ull: // Smooth, bare concrete.
            return RoadAsset::Pavement;
        }
    }
    if (detail == stoneDetail) {
        switch (image) {
        case 0x5880833C75BCF099ull:
        case 0xAF00E45CBACB77BCull:
        case 0x84DE0E9743F97A37ull:
        case 0xA9D683111878C9F6ull:
        case 0x8226042D16ED88CEull:
        case 0xE37ACCD62F2D8B54ull:
        case 0x9015BB32C961F90Dull:
        case 0x3910F863AE3E0AA2ull:
            return RoadAsset::Pavement;
        }
    }
    if (vertex == projectedDualUv && (detail == bitumenDetail || detail == stoneDetail)) {
        const auto asset = MatchRoadAsset(image, projected, pixel);
        if (asset == RoadAsset::Asphalt || asset == RoadAsset::Pavement || asset == RoadAsset::Kerb)
            return asset;
    }
    return RoadAsset::None;
}
} // namespace gpu::mc3pc
