#pragma once
#include "gpu/mc3/remaster/FontPages.h"

// These are identities and dimensions, not game textures. The renderer reads
// the source textures from the player's copy. Preserve the actual atlas layout
// so every digit, needle and map symbol still follows the game's mesh and UVs.
namespace gpu::mc3pc {

// Match a recovered texture to its consumers. A driver-set texture pack,
// another pass with the same bitmap or a different size must remain intact.
inline unsigned HudKind(uint64_t image, uint64_t indices, uint32_t side,
                        uint32_t format, uint64_t vertex, uint64_t pixel) {
    constexpr uint64_t overlay = 0x2FE59A541FEDD8A3ull, radar = 0x9D767D58FCC3E03Cull;
    constexpr uint64_t glyph = 0xC9398CD2E38481BCull, roads = 0x66F7798ACE2786B6ull;
    // The title switches the alpha test in the Arcade layout and draws
    // the same faces with a second fixed-function vertex declaration.
    const bool ink = pixel == glyph || pixel == 0xE28D1D56E8A7D4B2ull;
    if ((vertex == overlay || vertex == radar) && format == 0x0B &&
        (ink || (vertex == radar && pixel == roads && side == 256))) {
        if (side == 256 && image == 0x7867BD1BD5CB8458ull) return 23; // nitrous
        if (side == 256 && vertex == radar &&
            (image == 0xF4D526A1AA5FDC3Full || image == 0x3AC8218FC471A7AFull ||
             indices == 0xC75652F0F8D9F4E0ull))
            return 41; // bezel and radar mask, including palette variations
        if (side != 128) return 0;
        switch (image) {
        case 0x12DD2AC287765CCFull: return 21; // speed dial
        case 0x4DFDD7F0BBF1B051ull: return 22; // RPM and gear
        case 0x3FD4215E82D03F2Full: return 1;  // timing
        case 0x7D1BB79C22A92179ull: return 2;
        case 0xC1DC78B21A8AE0A7ull: return 3;  // capitals
        case 0x2822ECD1D5653CB2ull: return 4;
        case 0x18E5F6709D821D4Aull: return 5;  // speed digits
        case 0x845010E39F2CCD45ull: return 6;
        }
        // The P8 palette contains unused entries. Recognise the actual index
        // layouts of eight, nine and the last letters independently of these.
        switch (indices) {
        case 0x4057DC3AB06AA487ull: return 7;
        case 0xB28861B61EC94F58ull: return 8;
        case 0xCE9685979D1A00BCull: return 9;
        case 0xD867387F95CE40A5ull: return 10;
        }
    }
    // Menus, route instructions, names and subtitles can use other
    // vertex declarations. The complete AGE index layout is authoritative.
    if (side == 128 && format == 0x0B) return FontSheet(indices);
    if (vertex == radar && side == 256) {
        if (pixel == roads && format == 0x0F) {
            switch (image) {
            case 0x8043E2FBAAD14EEBull: // San Diego
            case 0xEA7E76F76B35FCB7ull: // Atlanta
            case 0xAEFE0A2886B6D477ull: // Detroit
            case 0xD0AA3951ADEFB50Full: // Tokyo
                return 40;
            }
        }
    }
    return 0;
}

} // namespace gpu::mc3pc
