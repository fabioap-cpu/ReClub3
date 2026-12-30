#pragma once

#include <algorithm>
#include <compare>
#include <cstdint>
#include <iterator>

#include "gpu/mc3/NativeShaders.h"
#include "gpu/shaders.h"

namespace gpu {
namespace native_layer_detail {

// Compare only fields that affect the fixed-function HLSL emitted by this
// title. A capture can have stale D3DTA operands and inactive texture stages.
// Do not merge commuted arguments. Their original source IDs are distinct.
enum Argument : unsigned { Diffuse, Current, Texture, Factor, Specular, Temporary };
enum Control : unsigned { AlphaTest = 1, Quad = 2, Negative = 4, Positive = 8 };
enum Sampling : unsigned {
    Image = 1, Texels = 2, Projected = 4, Shifted = 8,
    Spread = 16, KillZero = 32, WriteTemp = 64
};

constexpr unsigned PassAlpha = 0;
constexpr unsigned Op(unsigned opcode, unsigned a, unsigned b = 0) {
    return opcode * 64 + a * 8 + b;
}
constexpr unsigned Select(unsigned a) { return Op(2, a); }
constexpr unsigned Multiply(unsigned a, unsigned b) { return Op(4, a, b); }
constexpr unsigned DoubleProduct(unsigned a, unsigned b) { return Op(5, a, b); }
constexpr unsigned QuadProduct(unsigned a, unsigned b) { return Op(6, a, b); }
constexpr unsigned Subtract(unsigned a, unsigned b) { return Op(10, a, b); }
constexpr unsigned ByTextureAlpha(unsigned a, unsigned b) { return Op(14, a, b); }
constexpr unsigned AddModulated(unsigned a, unsigned b) { return Op(18, a, b); }

struct Layer {
    unsigned sampling, rgb, alpha;
    constexpr auto operator<=>(const Layer&) const = default;
};
struct Signature {
    unsigned control;
    Layer layer[4];
    constexpr auto operator<=>(const Signature&) const = default;
};
struct Source {
    Signature signature;
    std::uint64_t id;
};

// Each entry matches one pixel HLSL file by original source ID. A zero
// sampling mode is float4(1,1,1,1). A zero RGB operation ends the cascade.
// Rows are ordered lexicographically by control and the four layer triples.
inline constexpr Source kLayers[] = {
    {{0, {}}, 0x88afd8b83a319c90ULL},
    {{0, {{0, Select(Current), Select(Current)}}}, 0xc5d06d6b25ad095aULL},
    {{0, {{0, Select(Current), Select(Factor)}}}, 0xc793bc8b046e127aULL},
    {{0, {{Image, Select(Current), Select(Factor)}}}, 0x95f9824bf0bfd8eeULL},
    {{0, {{Image, Multiply(Diffuse, Texture), Multiply(Diffuse, Texture)}, {0, Select(Current), Select(Current)}}}, 0xc278162b5ec9e707ULL},
    {{0, {{Image, Multiply(Diffuse, Texture), Multiply(Diffuse, Texture)}, {Image | Shifted, Select(Current), Select(Texture)}}}, 0xf65f733929b35feeULL},
    {{0, {{Image, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0xb1abb96016740b8aULL},
    {{0, {{Image, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xc910735263c1d10aULL},
    {{0, {{Image, Multiply(Current, Texture), Multiply(Factor, Texture)}}}, 0x869a88116046737bULL},
    {{0, {{Image | Shifted, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0x9d69d9722438e57dULL},
    {{0, {{Image | Shifted, Multiply(Current, Texture), Multiply(Factor, Texture)}}}, 0x89df6cd653100eefULL},
    {{0, {{Image | Texels | Shifted, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xac09340953c41f21ULL},
    {{0, {{Image | Texels | Shifted, Multiply(Current, Texture), DoubleProduct(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x26e899260a61f44eULL},
    {{0, {{Image | Texels | Shifted, Multiply(Current, Texture), QuadProduct(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x04fc6df6dfd28a98ULL},
    {{0, {{Image | Shifted | Spread, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0x10d7b847451f965aULL},
    {{0, {{Image | Shifted | Spread, Multiply(Current, Texture), Multiply(Factor, Texture)}}}, 0x47c8b81e0af2f57bULL},
    {{0, {{Image | Texels | Shifted | Spread, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0xadffbe0e3054961eULL},
    {{0, {{Image | Texels | Shifted | Spread, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x902ab913b2a4d4bbULL},
    {{0, {{Image | Texels | Shifted | Spread, Multiply(Current, Texture), Multiply(Factor, Texture)}}}, 0x0ce8f57dcaf830c3ULL},
    {{AlphaTest, {{0, Select(Diffuse), Select(Current)}, {0, Select(Current), Select(Current)}}}, 0x69a831e418fd5125ULL},
    {{AlphaTest, {{0, Select(Current), Select(Current)}}}, 0x2740e5e957ad1d63ULL},
    {{AlphaTest, {{0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}}}, 0x7ea7d305176f3ef8ULL},
    {{AlphaTest, {{0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}}}, 0x81a51c4fd3ec3a18ULL},
    {{AlphaTest, {{0, Select(Current), Select(Current)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xf38babb54b04aac5ULL},
    {{AlphaTest, {{0, Select(Factor), Select(Current)}}}, 0x1bf7f55934e4c4a1ULL},
    {{AlphaTest, {{0, Select(Factor), Select(Current)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xcd81308803651b2bULL},
    {{AlphaTest, {{Image, Select(Texture), Select(Texture)}}}, 0x88d69dd4f2f646d9ULL},
    {{AlphaTest, {{Image, Select(Texture), Select(Texture)}, {Image, Multiply(Current, Texture), Select(Current)}}}, 0x0f57fc1e4390224eULL},
    {{AlphaTest, {{Image, Select(Texture), Select(Texture)}, {Image, Multiply(Current, Texture), Select(Factor)}}}, 0x00ca893707107411ULL},
    {{AlphaTest, {{Image, Select(Texture), Select(Texture)}, {Image, QuadProduct(Current, Texture), DoubleProduct(Current, Texture)}, {0, Multiply(Current, Factor), QuadProduct(Current, Diffuse)}, {0, Select(Current), Multiply(Current, Diffuse)}}}, 0x13950a44c68c7688ULL},
    {{AlphaTest, {{Image, Select(Texture), Select(Texture)}, {Image, ByTextureAlpha(Texture, Current), ByTextureAlpha(Texture, Current)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xe149b69f9c253962ULL},
    {{AlphaTest, {{Image, Select(Texture), Select(Factor)}}}, 0x578abf24802f33b0ULL},
    {{AlphaTest, {{Image, Multiply(Diffuse, Texture), Multiply(Diffuse, Texture)}, {0, Select(Current), Select(Current)}}}, 0x3c85a534ce989016ULL},
    {{AlphaTest, {{Image, Multiply(Diffuse, Texture), Multiply(Diffuse, Texture)}, {Image | Shifted, Select(Current), Select(Texture)}}}, 0x01b47f8272903606ULL},
    {{AlphaTest, {{Image, Multiply(Diffuse, Texture), Multiply(Current, Texture)}, {0, Select(Current), Select(Current)}}}, 0xcb3b932b2124fe76ULL},
    {{AlphaTest, {{Image, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0xc9398cd2e38481bcULL},
    {{AlphaTest, {{Image, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Select(Current), Select(Current)}}}, 0xe28d1d56e8a7d4b2ULL},
    {{AlphaTest, {{Image, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}}}, 0x79784c726afe1592ULL},
    {{AlphaTest, {{Image, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x66f7798ace2786b6ULL},
    {{AlphaTest, {{Image, Multiply(Current, Texture), Multiply(Current, Texture)}, {Image, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x25f54563778834f8ULL},
    {{AlphaTest, {{Image, Multiply(Current, Texture), Multiply(Factor, Texture)}}}, 0xe01815623e687e88ULL},
    {{AlphaTest, {{Image, Multiply(Current, Texture), Multiply(Factor, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x82950e51f525b79aULL},
    {{AlphaTest, {{Image, Multiply(Texture, Diffuse), Select(Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x0113b678760bc057ULL},
    {{AlphaTest, {{Image, Multiply(Texture, Diffuse), Multiply(Texture, Diffuse)}}}, 0xfe4edf84aeeea3f3ULL},
    {{AlphaTest, {{Image, Multiply(Texture, Diffuse), Multiply(Texture, Diffuse)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xb0557a7c49941005ULL},
    {{AlphaTest, {{Image, Multiply(Texture, Factor), Select(Texture)}}}, 0x58e9db628ed0429eULL},
    {{AlphaTest, {{Image, Multiply(Texture, Factor), Select(Texture)}, {Image, Select(Current), DoubleProduct(Current, Texture)}, {Image, Select(Current), Subtract(Current, Texture)}}}, 0xe322c4e5ced7add9ULL},
    {{AlphaTest, {{Image, Multiply(Texture, Factor), Multiply(Texture, Current)}}}, 0x0f3e3e1e58ce6c4fULL},
    {{AlphaTest, {{Image, Multiply(Texture, Factor), Multiply(Texture, Factor)}}}, 0x2d4efb38f6ebf99bULL},
    {{AlphaTest, {{Image, Multiply(Texture, Factor), Multiply(Texture, Factor)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x67324d96864f7e71ULL},
    {{AlphaTest, {{Image, Multiply(Factor, Texture), Multiply(Current, Texture)}}}, 0xb4bf561e1d30960eULL},
    {{AlphaTest, {{Image, Multiply(Factor, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xcd407e0dd40f4bebULL},
    {{AlphaTest, {{Image, Multiply(Factor, Texture), Multiply(Factor, Texture)}}}, 0x6d03735c9e507418ULL},
    {{AlphaTest, {{Image, DoubleProduct(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x72d5fa684a21fd4fULL},
    {{AlphaTest, {{Image | Texels, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0x5ee54b14de67db7aULL},
    {{AlphaTest, {{Image | Texels, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}, {0, Select(Current), Select(Current)}}}, 0x00501a999531357fULL},
    {{AlphaTest, {{Image | Projected, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x8ffb5a6535ec9b12ULL},
    {{AlphaTest, {{Image | Projected, Multiply(Current, Texture), Multiply(Current, Texture)}, {Image | Projected | Shifted, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xedcab6667d6861aeULL},
    {{AlphaTest, {{Image | Projected, Multiply(Texture, Diffuse), Select(Texture)}}}, 0x4258b15d9449a9edULL},
    {{AlphaTest, {{Image | Projected, Multiply(Texture, Diffuse), Select(Factor)}}}, 0xe5440752a938e2d9ULL},
    {{AlphaTest, {{Image | Projected, Multiply(Texture, Diffuse), Select(Factor)}, {0, Multiply(Current, Factor), Select(Current)}}}, 0x5fbcbf81e89d2a87ULL},
    {{AlphaTest, {{Image | Projected, Multiply(Texture, Factor), Multiply(Texture, Factor)}}}, 0x096335d602f02cd8ULL},
    {{AlphaTest, {{Image | Projected, DoubleProduct(Texture, Diffuse), PassAlpha}}}, 0x5afabbcb9bbbd2afULL},
    {{AlphaTest, {{Image | Projected, DoubleProduct(Texture, Diffuse), Select(Texture)}}}, 0x588220121e996696ULL},
    {{AlphaTest, {{Image | Projected, DoubleProduct(Texture, Diffuse), Select(Texture)}, {0, Multiply(Current, Factor), Select(Factor)}}}, 0x65eb947a376ee4beULL},
    {{AlphaTest, {{Image | Projected, DoubleProduct(Texture, Diffuse), Select(Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x3fbc3b199e7efd50ULL},
    {{AlphaTest, {{Image | Projected, DoubleProduct(Texture, Diffuse), Select(Texture)}, {0, Multiply(Factor, Current), Multiply(Factor, Current)}}}, 0x1fafe2968dffa752ULL},
    {{AlphaTest, {{Image | Projected, DoubleProduct(Texture, Diffuse), Select(Texture)}, {Image | Projected | Shifted, ByTextureAlpha(Texture, Current), Select(Texture)}}}, 0x5ba5753f19da587bULL},
    {{AlphaTest, {{Image | Projected, DoubleProduct(Texture, Diffuse), Multiply(Texture, Factor)}}}, 0x145d9d0199e4baefULL},
    {{AlphaTest, {{Image | Shifted, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0x9631fb17eeb9cc8aULL},
    {{AlphaTest, {{Image | Shifted, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x93d64e60e15781e3ULL},
    {{AlphaTest, {{Image | Shifted, Multiply(Current, Texture), Multiply(Factor, Texture)}}}, 0x7b18b9a8b3795b20ULL},
    {{AlphaTest, {{Image | Texels | Shifted, Select(Texture), Select(Texture)}}}, 0xb1e0edbb826e75e5ULL},
    {{AlphaTest, {{Image | Texels | Shifted, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x947f09525cedd902ULL},
    {{AlphaTest, {{Image | Texels | Shifted, Multiply(Texture, Diffuse), Multiply(Texture, Diffuse)}}}, 0xb744ebd0375dda49ULL},
    {{AlphaTest, {{Image | Texels | Shifted, DoubleProduct(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x7a395db628a970a2ULL},
    {{AlphaTest, {{Image | Projected | Shifted, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xf7502f9ac35318f8ULL},
    {{AlphaTest, {{Image | Projected | Shifted, Multiply(Current, Texture), Multiply(Current, Texture)}, {Image | Projected, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xeae85a9efa0eda13ULL},
    {{AlphaTest, {{Image | Projected | Shifted, DoubleProduct(Texture, Diffuse), Select(Texture)}, {0, Multiply(Current, Factor), Select(Current)}}}, 0x6b94272f2f141ad3ULL},
    {{AlphaTest, {{Image | Projected | Shifted, DoubleProduct(Texture, Diffuse), Select(Texture)}, {Image | Projected, ByTextureAlpha(Texture, Current), Select(Current)}, {0, Multiply(Current, Factor), Select(Current)}}}, 0xf27f7173857bc798ULL},
    {{AlphaTest, {{Image | Projected | Shifted, DoubleProduct(Texture, Diffuse), Multiply(Texture, Diffuse)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x6e0c9e471d80cc82ULL},
    {{AlphaTest, {{Image | Projected | Shifted, DoubleProduct(Texture, Diffuse), DoubleProduct(Texture, Diffuse)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x47888bc7aacf1668ULL},
    {{AlphaTest, {{Image | Shifted | Spread, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x15a966cb0c898875ULL},
    {{AlphaTest, {{Image | Texels | Shifted | Spread, Multiply(Current, Texture), Multiply(Current, Texture)}}}, 0xa85c207ab1d3156aULL},
    {{AlphaTest, {{Image | Texels | Shifted | Spread, Multiply(Current, Texture), Multiply(Current, Texture)}, {0, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0xb5a6f1498c2d9275ULL},
    {{AlphaTest, {{Image | Texels | Shifted | Spread, Multiply(Texture, Diffuse), Multiply(Texture, Diffuse)}}}, 0xf84d2bfeb7a0bdaaULL},
    {{AlphaTest, {{Image | Projected | KillZero, Multiply(Current, Texture), Multiply(Current, Texture)}, {Image | Projected | Shifted, Multiply(Current, Factor), Multiply(Current, Factor)}}}, 0x6882c07a76e6c3b0ULL},
    {{AlphaTest, {{Image | Projected | KillZero, DoubleProduct(Texture, Diffuse), Select(Texture)}}}, 0x0aee6e21f9768986ULL},
    {{AlphaTest, {{Image | WriteTemp, Multiply(Texture, Diffuse), Select(Texture)}, {Image, Multiply(Texture, Factor), Select(Texture)}, {0, AddModulated(Temporary, Current), Select(Temporary)}}}, 0xf8021e027f189eb0ULL},
    {{AlphaTest | Quad, {{Image | Texels, Select(Texture), Select(Texture)}}}, 0x7d460b07e559e644ULL},
    {{Negative, {}}, 0x8118fd39c52b7dacULL},
    {{Positive, {}}, 0xb25e402877081e4eULL},
};
static_assert(std::is_sorted(std::begin(kLayers), std::end(kLayers),
    [](const Source& a, const Source& b) { return a.signature < b.signature; }));

// PixelKey::ff stores op, arg1, arg2, arg0. The effects above do not use
// arg0. Restrict the match to their operators and plain D3DTA operands.
inline bool Operation(const std::uint32_t* words, bool alpha, unsigned& result) noexcept {
    const unsigned op = words[0];
    const unsigned a = words[1] & 0x3f, b = words[2] & 0x3f;
    if (alpha && op <= 1) {
        result = PassAlpha;
        return true;
    }
    if (op == 2 || op == 3 || (alpha && op >= 18 && op <= 21)) {
        const unsigned selected = op == 3 ? b : a;
        if (selected > Temporary) return false;
        result = Select(selected);
        return true;
    }
    if (a > Temporary || b > Temporary) return false;
    switch (op) {
        case 4: case 5: case 6: case 10: case 14: case 18:
            result = Op(op, a, b);
            return true;
        default: return false;
    }
}

inline std::uint64_t SourceId(const PixelKey& key) noexcept {
    if (key.programmable || key.two_sided || g_shader_hooks || !g_reversed_depth) return 0;
    // Declarations for all four textures enter the source even if the
    // combiner stops early. A 2D resource and an empty slot declare the
    // same interface. 3D, cube and comparison textures do not.
    for (const TexInfo& tex : key.tex)
        if (tex.shadow || (tex.kind != kTexNone && tex.kind != kTex2D)) return 0;

    Signature shape{};
    if (key.alphatest) shape.control |= AlphaTest;
    if (key.quad) shape.control |= Quad;
    if (key.signed_part) shape.control |= key.signed_part < 0 ? Negative : Positive;
    for (unsigned i = 0; i != 4; ++i) {
        const auto* words = key.ff[i];
        if (words[0] <= 1) break;
        auto& layer = shape.layer[i];
        const TexInfo& texture = key.tex[i];
        if (texture.kind == kTex2D) {
            layer.sampling = Image;
            if (texture.rect) layer.sampling |= Texels;
            if (key.proj & (1u << i)) layer.sampling |= Projected;
            if (texture.flags & kTexTarget) layer.sampling |= Shifted;
            if (texture.flags & kTexWide) layer.sampling |= Spread;
        }
        if (key.alphakill & (1u << i)) layer.sampling |= KillZero;
        if (words[8] == 5) layer.sampling |= WriteTemp;
        if (!Operation(words, false, layer.rgb) || !Operation(words + 4, true, layer.alpha))
            return 0;
    }
    const auto hit = std::lower_bound(std::begin(kLayers), std::end(kLayers), shape,
        [](const Source& row, const Signature& wanted) { return row.signature < wanted; });
    return hit != std::end(kLayers) && hit->signature == shape ? hit->id : 0;
}

}  // namespace native_layer_detail

// Second lookup after the direct PixelHash misses. Never translates a shader.
inline NativeShader FindNativeLayerShader(const PixelKey& key) noexcept {
    const auto source = native_layer_detail::SourceId(key);
    return source ? FindNativeShaderBySource(source) : NativeShader{};
}

}  // namespace gpu
