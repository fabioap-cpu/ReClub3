#pragma once

// Select only surface families tied to the actual bound textures and the
// original shader pair. A shader shared with a lamp, decal, or transparency
// pass does not make that pass a painted car or a road.
#include "gpu/mc3/remaster/RoadSurfaceBindings.h"
#include "gpu/mc3/remaster/Grass.h"
#include <cstdint>

namespace gpu::mc3pc {

// Stable profile numbers in shaders/remaster/profiles.tsv.
enum class Material : std::uint32_t {
    Original, Paint, Glass, Metal, Asphalt, Pavement, Kerb, Facade, Sky, TrafficOdyssey, TrafficCivic, CitySurface, Plate, Grass, Water, Vegetation = 16, Count
};

struct MaterialImage {
    std::uint32_t width{}, height{}, format{};
    bool rendered{};
    bool mirror() const noexcept {
        return rendered && format == 6 && width == 256 && height == 256;
    }
};

struct MaterialPass {
    std::uint64_t vertex{}, pixel{}, image{};
    std::uint32_t primitive{}, cull{}, mask{};
    bool solid{}, alpha{}, depthWrite{}, inverseAlpha{};
    MaterialImage texture[4]{};
    std::uint32_t count{};
    bool blending{};
    std::uint64_t secondaryImage{};
};

inline Material SelectMaterial(const MaterialPass& draw) noexcept {
    const auto& t = draw.texture;
    // The animated water layer is the second image. Its first stage
    // rotates through bump frames, so matching it would miss valid draws.
    const bool waterImage = draw.secondaryImage == 0xBCF406C3E8CEDE68ull ||
                            draw.secondaryImage == 0xBD7373C159336BAEull ||
                            draw.secondaryImage == 0x03CCC0F92326FF59ull;
    if (waterImage && (draw.vertex == 0xE07AA8042AD9EE0Eull ||
                       draw.vertex == 0x8B9C7ADC275C8DCFull) && draw.pixel == 0xCD5E8D9111E3AD08ull &&
        draw.primitive == 6 && draw.depthWrite && draw.alpha && draw.cull == 1 && draw.mask == 7 &&
        !t[0].rendered && !t[1].rendered && t[0].width == 128 && t[0].height == 128 &&
        t[1].format == 15 && t[1].width == 128 && t[1].height == 128 && !t[2].width && !t[3].width)
        return Material::Water;
    // Four corners of one personalised plate. The texture and lettering
    // change with the owner. Never tint other vehicle strips or the HUD.
    if (draw.vertex == 0xD0F2E656BB8639B4ull && draw.pixel == 0x5AFABBCB9BBBD2AFull &&
        draw.primitive == 6 && draw.count == 4 && draw.depthWrite && draw.solid &&
        !draw.blending && !draw.alpha && !draw.inverseAlpha && draw.cull == 1 && draw.mask == 7 &&
        !t[0].rendered && t[0].format == 6 && t[0].width == 128 && t[0].height == 64 &&
        !t[1].width && !t[2].width && !t[3].width)
        return Material::Plate;
    if (draw.inverseAlpha) {
        if (draw.solid || draw.alpha || draw.primitive != 6 || !draw.depthWrite || draw.cull != 1 ||
            draw.mask != 15 || draw.vertex != 0xD0F2E656BB8639B4ull || draw.pixel != 0x65EB947A376EE4BEull ||
            t[0].rendered || t[0].width != 256 || t[0].height != 128 || t[0].format != 12 ||
            t[1].width || t[2].width || t[3].width)
            return Material::Original;
        if (draw.image == 0xE3F5C531504DF674ull) return Material::TrafficOdyssey;
        if (draw.image == 0x989F1356DD9CA36Cull) return Material::TrafficCivic;
        return Material::Original;
    }
    if (t[0].rendered || t[1].rendered) {
        // The game renders the car environment into 256-square views. The
        // diffuse P8 mask can be updated by damage and custom paint jobs.
        if (draw.primitive != 6 || !draw.depthWrite || draw.cull != 1)
            return Material::Original;
        if (draw.solid && draw.mask == 15 && t[0].mirror()) {
            if (draw.vertex == 0x35898A5A504C50A9ull && draw.pixel == 0x6840EBF58F932A3Dull &&
                !t[1].rendered && t[1].format == 11 && t[1].width == t[1].height &&
                (t[1].width == 8 || t[1].width == 128 || t[1].width == 256 || t[1].width == 512) &&
                t[2].mirror() && t[3].width == 0)
                return Material::Paint;
            if (draw.vertex == 0x568D91D70F15B58Aull && draw.pixel == 0x6E0C9E471D80CC82ull &&
                t[1].width == 0 && t[2].width == 0)
                return Material::Metal;
        }
        // The lens draw shares this glass texture and vertex program. Its
        // different pixel program is intentional. Leave the brake lights alone.
        if (draw.alpha && draw.mask == 7 && !t[0].rendered && t[1].mirror() &&
            draw.vertex == 0x8CF24BDC4CA71937ull && draw.pixel == 0x8C642A35F6609269ull &&
            draw.image == 0x05EEB79DC3F3D6D6ull && t[0].format == 12 && t[0].width == 8 && t[0].height == 8)
            return Material::Glass;
        return Material::Original;
    }
    if (!draw.image || t[2].rendered) return Material::Original;
    if (draw.alpha && draw.depthWrite && draw.mask == 15 && draw.primitive == 6 &&
        draw.cull == 1 && draw.vertex == 0x9D767D58FCC3E03Cull &&
        draw.pixel == 0x66F7798ACE2786B6ull && !t[1].width && !t[2].width && !t[3].width) {
        switch (draw.image) {
        case 0x297ACF0DFA3B2DADull: case 0x39660F34DFC2C33Cull: case 0x58443AE12FF42D4Cull:
        case 0x58C3B9FFF9B96C53ull: case 0x851505A4BD11F9D2ull: case 0xC527913755C10279ull:
        case 0xC8BF69BFA151190Bull: case 0x0C4400584C02AA1Aull: case 0xF482242A98A41E92ull:
        case 0xD00D2F39F26C2ED3ull:
            return Material::Vegetation;
        }
    }
    // The enabled ONE/ZERO blend has the same RGB result as an opaque pass.
    // None of the auxiliary render targets or screen composites get here.
    // The single-texture grass passes also occur as plain opaque strips.
    // Never promote roads or vegetation by colour, dimensions or VS alone.
    if (draw.solid && draw.depthWrite && draw.mask == 15 && draw.primitive == 6 &&
        draw.cull == 1 && !t[1].width && !t[2].width && !t[3].width &&
        draw.pixel == 0x66F7798ACE2786B6ull &&
        (draw.vertex == 0x9D767D58FCC3E03Cull || draw.vertex == 0x9C363A605C7F4AA1ull) &&
        MatchTurf(draw.image,t[0].format,t[0].width,t[0].height) != TurfLayout::None)
        return Material::Grass;
    auto road = MatchRoadAsset(draw.image, draw.vertex, draw.pixel);
    if (draw.solid && draw.depthWrite && draw.mask == 15 &&
        draw.primitive == 6 && draw.cull == 1 && !t[2].width && !t[3].width &&
        (road == RoadAsset::None || IsSanDiegoFreeway(draw.image))) {
        const auto verified = MatchAdditionalRoad(draw.image,draw.secondaryImage,draw.vertex,draw.pixel);
        if (verified != RoadAsset::None) road = verified;
    }
    switch (road) {
        case RoadAsset::Asphalt:
            if (draw.depthWrite && draw.solid && draw.mask == 15) return Material::Asphalt;
            break;
        case RoadAsset::Pavement:
            if (draw.depthWrite && draw.solid && draw.mask == 15) return Material::Pavement;
            break;
        case RoadAsset::Kerb:
            if (draw.depthWrite && draw.solid && draw.mask == 15) return Material::Kerb;
            break;
        case RoadAsset::Facade:
            if (draw.depthWrite && (draw.solid || draw.alpha) && (draw.mask == 15 || draw.mask == 7))
                return Material::Facade;
            break;
        case RoadAsset::Sky:
            if (!draw.depthWrite && draw.solid && draw.mask == 15) return Material::Sky;
            break;
        default: break;
    }
    return Material::Original;
}

}  // namespace gpu::mc3pc
