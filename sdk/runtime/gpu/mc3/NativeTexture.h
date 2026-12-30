#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

#include "gpu/texture.h"

namespace gpu {

// The header is captured independently of the pixels and of the P8 palette.
// format points into the immutable Format() table. It owns no guest memory.
struct NativeTextureBinding {
    TextureDesc desc{};
    const FormatInfo* format = nullptr;
    explicit operator bool() const { return format != nullptr; }
};

inline NativeTextureBinding ResolveNativeTexture(uint32_t header) {
    NativeTextureBinding image;
    if (header && Describe(header, image.desc)) image.format = &Format(image.desc.format);
    return image;
}

// Lifetime is exactly one draw. The producer's header ring and resource fences
// still protect live memory. A callback can change bindings during this draw.
class NativeTextureBindings {
public:
    const NativeTextureBinding& resolve(size_t stage, uint32_t header, bool refresh = false) {
        auto& slot = slots_[stage];
        const uint64_t generation = header ? TextureWriteGeneration() : 0;
        if (refresh || slot.header != header || slot.generation != generation) {
            slot.image = ResolveNativeTexture(header);
            slot.header = header;
            slot.generation = generation;
        }
        return slot.image;
    }

    const NativeTextureBinding& operator[](size_t stage) const { return slots_[stage].image; }

private:
    struct Slot {
        NativeTextureBinding image;
        uint64_t generation = 0;
        uint32_t header = 0;
    };
    std::array<Slot, 4> slots_{};
};

// The usual case is a stable epoch across thousands of bindings. A write to
// any resource forces a range lookup before reusing this particular texture.
struct NativeTextureWrites {
    uint64_t generation = 0;
    uint64_t lastWrite = 0;

    bool changed(uint32_t data, uint32_t bytes) {
        const auto now = TextureWriteGeneration();
        if (now == generation) return false;
        const auto previous = lastWrite;
        lastWrite = DirtyEpoch(data, bytes);
        generation = now;
        return previous != lastWrite;
    }
};

enum class NativeTextureMode : uint8_t { Blocks, LinearBgra, MortonBgra, MortonP8, Converted, LinearConverted };

struct NativeTextureRows {
    std::span<const uint8_t> bytes;
    uint32_t pitch = 0;
    NativeTextureMode mode = NativeTextureMode::Converted;
};

// Borrowed rows are consumed immediately into the D3D12 upload allocation.
// No texture address, palette or temporary vector escapes the current upload.
class NativeTextureUpload {
public:
    NativeTextureUpload(const TextureDesc& desc, const FormatInfo& format,
                        const uint8_t* pixels, const uint32_t* palette)
        : desc_(desc), pixels_(pixels), palette_(palette) {
        if (desc.linear) {
            if (format.host == Host::BGRA8 && !desc.cube && desc.depth == 1 &&
                desc.levels == 1 && desc.pitch >= size_t(desc.width) * 4) {
                if (desc.format == 0x12 || desc.format == 0x06)
                    mode_ = NativeTextureMode::LinearBgra;
#if defined(__SSE2__) || defined(_M_X64)
                // XRGB needs opaque alpha. ABGR needs red and blue exchanged.
                if (desc.format == 0x1E || desc.format == 0x07 ||
                    desc.format == 0x3F || desc.format == 0x3A)
                    mode_ = NativeTextureMode::LinearConverted;
#endif
            }
            return;
        }

        if (!desc.levels || desc.levels > ranges_.size()) return;
        if (format.compressed && (format.host == Host::BC1 || format.host == Host::BC2 || format.host == Host::BC3))
            mode_ = NativeTextureMode::Blocks;
        else if (format.swizzled && desc.depth == 1 &&
                 std::has_single_bit(desc.width) && std::has_single_bit(desc.height)) {
            if (desc.format == 0x06) mode_ = NativeTextureMode::MortonBgra;
            if (desc.format == 0x0B && palette_) mode_ = NativeTextureMode::MortonP8;
        }
        if (mode_ == NativeTextureMode::Converted) return;

        uint32_t offset = 0;
        for (uint32_t mip = 0; mip < desc.levels; ++mip) {
            const uint32_t w = std::max(desc.width >> mip, 1u);
            const uint32_t pitch = format.compressed ? ((w + 3) / 4) * format.bits : w * 4;
            const uint32_t size = LevelSize(desc, mip);
            ranges_[mip] = {offset, size, pitch};
            offset += size;
        }
        // Face padding follows the complete Xbox chain. The host can expose
        // fewer levels when the base of a BC texture needs block padding.
        if (desc.cube) faceStride_ = (offset + 127) & ~127u;
    }

    NativeTextureRows level(uint32_t face, uint32_t mip, bool requestCopy = false) {
        if (!pixels_ || mip >= desc_.levels || face >= (desc_.cube ? 6u : 1u)) return {};
        if (!requestCopy && mode_ == NativeTextureMode::LinearBgra)
            return {{pixels_, size_t(desc_.pitch) * desc_.height}, desc_.pitch, mode_};
#if defined(__SSE2__) || defined(_M_X64)
        if (!requestCopy && mode_ == NativeTextureMode::LinearConverted) {
            scratch_.resize(size_t(desc_.width) * desc_.height * 4);
            if (desc_.format == 0x1E || desc_.format == 0x07) linear<true>();
            else linear<false>();
            return {scratch_, desc_.width * 4, mode_};
        }
#endif
        if (!requestCopy && mode_ != NativeTextureMode::Converted) {
            const auto& range = ranges_[mip];
            const auto* src = pixels_ + size_t(face) * faceStride_ + range.offset;
            if (mode_ == NativeTextureMode::Blocks) return {{src, range.size}, range.pitch, mode_};
#if defined(__SSE2__) || defined(_M_X64)
            const uint32_t w = desc_.width >> mip, h = desc_.height >> mip;
            if (w >= 4 && h >= 2) {
                scratch_.resize(size_t(w) * h * 4);
                if (mode_ == NativeTextureMode::MortonP8) morton<true>(src, w, h);
                else morton<false>(src, w, h);
                return {scratch_, range.pitch, mode_};
            }
#endif
        }

        // Covers small mips, depth, YUV, remaining swizzles and
        // all observers that require the original tightly packed vector.
        uint32_t pitch;
        DecodeLevel(desc_, mip, face, pixels_, palette_, scratch_, pitch);
        return {scratch_, pitch, NativeTextureMode::Converted};
    }

    const std::vector<uint8_t>& decoded() const { return scratch_; }

private:
#if defined(__SSE2__) || defined(_M_X64)
    // Linear rows can have padding and need not begin on a SIMD boundary.
    // Read exactly the active pixels, including short tails at a page edge.
    template<bool opaque>
    void linear() {
        const auto alpha = _mm_set1_epi32(int(0xFF000000u));
        const auto redBlue = _mm_set1_epi32(0x00FF00FF);
        for (uint32_t y = 0; y < desc_.height; ++y) {
            const auto* src = pixels_ + size_t(y) * desc_.pitch;
            auto* dst = scratch_.data() + size_t(y) * desc_.width * 4;
            uint32_t x = 0;
            for (; x + 4 <= desc_.width; x += 4) {
                auto pixels = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + x * 4));
                if constexpr (opaque) {
                    pixels = _mm_or_si128(pixels, alpha);
                } else {
                    const auto rb = _mm_and_si128(pixels, redBlue);
                    pixels = _mm_or_si128(_mm_andnot_si128(redBlue, pixels),
                                          _mm_or_si128(_mm_slli_epi32(rb, 16), _mm_srli_epi32(rb, 16)));
                }
                _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + x * 4), pixels);
            }
            for (; x < desc_.width; ++x) {
                const auto* p = src + x * 4;
                auto* o = dst + x * 4;
                o[0] = p[opaque ? 0 : 2];
                o[1] = p[1];
                o[2] = p[opaque ? 2 : 0];
                o[3] = opaque ? 255 : p[3];
            }
        }
    }

    // A 4x2 tile is eight consecutive Morton texels. Bits X0 Y0 X1
    // are internal to a tile. The remaining bits start with Y1 then X2.
    // Once an axis runs out, the other axis occupies all remaining bits.
    template<bool indexed>
    void morton(const uint8_t* src, uint32_t w, uint32_t h) {
        uint32_t mx = 0, my = 0, bit = 8;
        for (uint32_t x = 4, y = 2; x < w || y < h; x *= 2, y *= 2) {
            if (y < h) { my |= bit; bit <<= 1; }
            if (x < w) { mx |= bit; bit <<= 1; }
        }
        uint32_t sy = 0;
        for (uint32_t y = 0; y < h; y += 2, sy = (sy - my) & my) {
            uint8_t* row = scratch_.data() + size_t(y) * w * 4;
            uint32_t sx = 0;
            for (uint32_t x = 0; x < w; x += 4, sx = (sx - mx) & mx) {
                const auto* p = src + size_t(sx | sy) * (indexed ? 1u : 4u);
                __m128i even, odd;
                if constexpr (indexed) {
                    even = _mm_setr_epi32(palette_[p[0]], palette_[p[1]], palette_[p[4]], palette_[p[5]]);
                    odd = _mm_setr_epi32(palette_[p[2]], palette_[p[3]], palette_[p[6]], palette_[p[7]]);
                } else {
                    const auto a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
                    const auto b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p + 16));
                    even = _mm_unpacklo_epi64(a, b);
                    odd = _mm_unpackhi_epi64(a, b);
                }
                _mm_storeu_si128(reinterpret_cast<__m128i*>(row + x * 4), even);
                _mm_storeu_si128(reinterpret_cast<__m128i*>(row + (w + x) * 4), odd);
            }
        }
    }
#endif

    struct Range { uint32_t offset, size, pitch; };
    TextureDesc desc_;
    const uint8_t* pixels_;
    const uint32_t* palette_;
    NativeTextureMode mode_ = NativeTextureMode::Converted;
    std::array<Range, 15> ranges_; // four-bit mip count
    uint32_t faceStride_ = 0;
    std::vector<uint8_t> scratch_;
};

} // namespace gpu
