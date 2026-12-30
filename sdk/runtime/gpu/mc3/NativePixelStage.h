#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>

#include "gpu/shaders.h"

namespace gpu {

// All words contributing to PixelKey are retained, including the terminating
// fixed stage and unused combiner operands. Texture bindings arrive later.
struct NativePixelStage {
    struct Fixed {
        std::uint32_t operations[4][9];
        std::uint8_t fallback[4];
    };
    struct Program {
        std::uint32_t count;
        std::uint32_t rgbIn[8], rgbOut[8], alphaIn[8], alphaOut[8];
        std::uint32_t finalABCD, finalEFG;
        std::uint32_t modes, dotMapping, inputTexture, compareMode;
    };
    enum : std::uint8_t { Flat = 1, TwoSided = 2, AlphaTest = 4 };
    bool programmable = false;
    std::uint8_t alphaKill = 0;
    std::uint8_t projected = 0;
    std::uint8_t flags = 0;
    union {
        Fixed fixed{};
        Program program;
    };
};
static_assert(std::is_trivially_copyable_v<NativePixelStage>);
static_assert(sizeof(NativePixelStage) == 160);

namespace native_pixel_detail {

constexpr std::uint32_t kSelectFirst = 2, kSelectSecond = 3;
constexpr std::uint32_t kBlendTextureAlpha = 14, kBlendTextureAlphaPm = 16;
constexpr std::uint32_t kModulateAlphaAddColour = 18, kModulateInvColourAddAlpha = 21;
constexpr std::uint32_t kMultiplyAdd = 23, kLerp = 24;
constexpr std::uint32_t kCurrent = 1, kTexture = 2;
constexpr std::uint8_t kPassColour = 1, kPassAlpha = 2;

// The two operations can independently fall back to CURRENT for a missing
// texture. Decide this before submission, while the original operands are hot.
inline bool NeedsTexture(const std::uint32_t* operation, bool alpha) {
    const auto op = operation[0];
    if (op <= 1) return false;
    if (op == kBlendTextureAlpha || op == kBlendTextureAlphaPm) return true;
    const auto isTexture = [](std::uint32_t arg) { return (arg & 0xFu) == kTexture; };
    const bool alphaFirst = alpha && op >= kModulateAlphaAddColour && op <= kModulateInvColourAddAlpha;
    return (op != kSelectSecond && isTexture(operation[1])) ||
           (op != kSelectFirst && !alphaFirst && isTexture(operation[2])) ||
           ((op == kMultiplyAdd || op == kLerp) && isTexture(operation[3]));
}

// Some operations use coordinates without fetching a texture. Other modes
// depend on the dimension and shadow format of the bound resource.
inline std::uint32_t TextureModes(std::uint32_t modes, const TexInfo tex[4]) {
    std::uint32_t result = 0;
    for (unsigned i = 0; i != 4; ++i) {
        auto mode = (modes >> (5 * i)) & 0x1Fu;
        const auto& texture = tex[i];
        if (!texture.kind && mode != 4 && mode != 5 && mode != 0xA && mode != 0x11) {
            mode = 0;
        } else if (mode >= 1 && mode <= 3) {
            mode = texture.kind == kTexCube ? 3 : (texture.kind == kTex3D || texture.shadow) ? 2 : 1;
        } else if (mode == 0xD || mode == 0xE) {
            mode = texture.kind == kTexCube ? 0xE : 0xD;
        }
        result |= mode << (5 * i);
    }
    return result;
}

}  // namespace native_pixel_detail

// The caller remaps fixed-function point sprites to stage zero first.
inline NativePixelStage CaptureNativePixelStage(const State& state) {
    NativePixelStage stage{};
    for (unsigned i = 0; i != 4; ++i) {
        if (state.tss[i][kTssAlphaKill] == 4) stage.alphaKill |= std::uint8_t(1u << i);
    }
    if (state.simple[kMShadeMode >> 2] == 0x1D00) stage.flags |= NativePixelStage::Flat;
    if (state.rs[kRsTwoSidedLighting]) stage.flags |= NativePixelStage::TwoSided;
    if (state.simple[kMAlphaTestEnable >> 2]) stage.flags |= NativePixelStage::AlphaTest;

    if (state.ps) {
        const auto& words = state.ps->def;
        stage.programmable = true;
        stage.program = {};
        auto& program = stage.program;
        std::memcpy(program.alphaIn, words, sizeof(program.alphaIn));
        std::memcpy(program.alphaOut, words + 26, sizeof(program.alphaOut));
        std::memcpy(program.rgbIn, words + 34, sizeof(program.rgbIn));
        std::memcpy(program.rgbOut, words + 45, sizeof(program.rgbOut));
        program.finalABCD = words[8];
        program.finalEFG = words[9];
        program.compareMode = words[42];
        program.count = words[53];
        program.dotMapping = words[55];
        program.inputTexture = words[56];
        program.modes = state.rs[kRsPsTextureModes];
    } else {
        const bool program = (state.vs_handle & 1u) && state.vs && !state.vs->program.empty();
        for (unsigned i = 0; i != 4; ++i) {
            const auto& t = state.tss[i];
            const std::uint32_t words[] = {
                t[kTssColorOp], t[kTssColorArg1], t[kTssColorArg2], t[kTssColorArg0],
                t[kTssAlphaOp], t[kTssAlphaArg1], t[kTssAlphaArg2], t[kTssAlphaArg0], t[kTssResultArg]
            };
            std::memcpy(stage.fixed.operations[i], words, sizeof(words));
            auto& fallback = stage.fixed.fallback[i];
            if (native_pixel_detail::NeedsTexture(words, false)) fallback |= native_pixel_detail::kPassColour;
            if (native_pixel_detail::NeedsTexture(words + 4, true)) fallback |= native_pixel_detail::kPassAlpha;
            if (program || (t[kTssTextureTransformFlags] & 0x100u)) stage.projected |= std::uint8_t(1u << i);
            if (words[0] <= 1) break;
        }
    }
    return stage;
}

inline PixelKey ResolveNativePixelStage(const NativePixelStage& stage, const TexInfo tex[4]) {
    static_assert(std::is_trivially_copyable_v<PixelKey>);
    PixelKey key;
    std::memset(static_cast<void*>(&key), 0, sizeof(key));
    std::memcpy(key.tex, tex, sizeof(key.tex));
    key.flat = (stage.flags & NativePixelStage::Flat) != 0;
    key.two_sided = (stage.flags & NativePixelStage::TwoSided) != 0;
    key.alphatest = (stage.flags & NativePixelStage::AlphaTest) != 0;
    key.alphakill = stage.alphaKill;

    if (stage.programmable) {
        const auto& program = stage.program;
        key.programmable = 1;
        key.count = program.count;
        std::memcpy(key.rgb_in, program.rgbIn, sizeof(key.rgb_in));
        std::memcpy(key.rgb_out, program.rgbOut, sizeof(key.rgb_out));
        std::memcpy(key.a_in, program.alphaIn, sizeof(key.a_in));
        std::memcpy(key.a_out, program.alphaOut, sizeof(key.a_out));
        key.final_abcd = program.finalABCD;
        key.final_efg = program.finalEFG;
        key.tex_modes = native_pixel_detail::TextureModes(program.modes, tex);
        key.dot_mapping = program.dotMapping;
        key.input_texture = program.inputTexture;
        key.compare_mode = program.compareMode;
    } else {
        std::memcpy(key.ff, stage.fixed.operations, sizeof(key.ff));
        key.proj = stage.projected;
        for (unsigned i = 0; i != 4; ++i) {
            if (tex[i].kind) continue;
            const auto fallback = stage.fixed.fallback[i];
            if (fallback & native_pixel_detail::kPassColour) {
                key.ff[i][0] = native_pixel_detail::kSelectFirst;
                key.ff[i][1] = native_pixel_detail::kCurrent;
            }
            if (fallback & native_pixel_detail::kPassAlpha) {
                key.ff[i][4] = native_pixel_detail::kSelectFirst;
                key.ff[i][5] = native_pixel_detail::kCurrent;
            }
        }
    }
    // D3D12 selects quad and signed_part only after binding the four textures.
    return key;
}

}  // namespace gpu
