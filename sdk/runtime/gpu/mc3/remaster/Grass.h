#pragma once
#include <cstdint>

namespace gpu::mc3pc {

// Identified from level zero in the AGE city banks. Some atlases include
// exposed earth or stone plaques, so the layout is part of the material.
// Values are carried by MaterialAxes::paneLayout.y for the grass PS only.
enum class TurfLayout : std::uint32_t { None, Lawn, Track, Verge, Dry, Memorial };

constexpr TurfLayout TurfForImage(std::uint64_t image) noexcept {
    switch (image) {
        case 0x776DD9BCFA74962Aull: return TurfLayout::Memorial;
        case 0x21626ECADC157149ull: return TurfLayout::Lawn;
        case 0x3683857F9F3BD767ull: return TurfLayout::Track;
        case 0xED71AC722DDE233Bull: return TurfLayout::Verge;
        case 0xF46A2FF3817ED704ull: return TurfLayout::Dry;
        default: return TurfLayout::None;
    }
}

constexpr TurfLayout MatchTurf(std::uint64_t image, std::uint32_t format,
                               std::uint32_t width, std::uint32_t height) noexcept {
    const auto layout = TurfForImage(image);
    const auto size = layout == TurfLayout::Memorial ? 256u : 128u;
    return format == 15 && width == size && height == size ? layout : TurfLayout::None;
}

}  // namespace gpu::mc3pc
