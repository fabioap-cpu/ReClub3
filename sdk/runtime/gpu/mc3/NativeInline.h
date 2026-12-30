#pragma once

// MC3 emits one contiguous vertex array between BeginPush and EndPush.
// These are return PCs in the verified Xbox image, not addresses of host
// functions. Other callers and modified command sequences remain on the
// general command interpreter.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>

#include "gpu/vertex.h"

namespace gpu::mc3pc {

struct InlineSite {
    uint32_t beginReturn, endReturn, vertexWords;  // 0 for the variable-size writer
};
inline constexpr std::array<InlineSite, 9> kInlineSites{{
    {0x00041504, 0x000415AF, 24},
    {0x00041D72, 0x00041E79, 40},
    {0x000E3933, 0x000E3A12, 32},
    {0x002D1A2F, 0x002D1B0A, 32},
    {0x002D1C51, 0x002D1D2E, 32},
    {0x002D1E06, 0x002D1EE3, 32},
    {0x002D20BE, 0x002D21A8, 32},
    {0x002D5DBE, 0x002D5F02, 0},
    {0x00332969, 0x00332A48, 32},
}};

struct InlineReservation {
    size_t site = kInlineSites.size();
    uint32_t words = 0;
};

inline InlineReservation BeginInline(uint32_t caller, uint32_t words) {
    for (size_t i = 0; i < kInlineSites.size(); ++i)
        if (kInlineSites[i].beginReturn == caller) return {i, words};
    return {};
}

// A view, valid only until the UP ring takes its fenced copy. No pointer to
// scratch storage may escape to the renderer or the queue.
struct NativeInline {
    MeshPrimitive primitive = MeshPrimitive::TriangleStrip;
    const uint8_t* vertices = nullptr;
    uint32_t count = 0, stride = 0;
};

enum class InlineRoute : uint8_t { Direct, Reference, Caller, Range, Shape, Layout, InvalidEnd, Count };

// Check the five framing words, never the vertex data. The dynamic writer
// at 002D5E40 patches its final word count and can submit less than reserved.
inline InlineRoute CaptureNativeInline(InlineReservation reservation, uint32_t caller,
                                       std::span<const uint8_t> block, uint32_t stride, NativeInline& result) {
    if (reservation.site >= kInlineSites.size()) return InlineRoute::Caller;
    const auto& site = kInlineSites[reservation.site];
    if (site.endReturn != caller) return InlineRoute::Caller;
    const size_t words = block.size() / 4;
    if (block.size() % 4 || words <= 5 || words > reservation.words || words > 5 + 0x7ff)
        return InlineRoute::Range;
    const uint32_t payload = uint32_t(words - 5);
    if (site.vertexWords && (site.vertexWords != payload || reservation.words != words))
        return InlineRoute::Range;
    auto word = [&](size_t i) {
        uint32_t value;
        std::memcpy(&value, block.data() + i * 4, sizeof(value));
        return value;
    };
    constexpr uint32_t boundary = 0x000417fc;
    const uint32_t prim = word(1);
    if (word(0) != boundary || word(2) != (0x40001818u | (payload << 18)) ||
        word(words - 2) != boundary || word(words - 1) != 0 ||
        prim < 1 || prim > 10 || (site.vertexWords && prim != uint32_t(MeshPrimitive::TriangleStrip)))
        return InlineRoute::Shape;
    const uint32_t bytes = payload * 4;
    if (!stride || bytes % stride || (site.vertexWords && bytes / stride != 4))
        return InlineRoute::Layout;
    // The eight fixed sites always submit four vertices. For the other site
    // use the actual stride of the active FVF or declaration.
    result = {MeshPrimitive(prim), block.data() + 12, bytes / stride, stride};
    return InlineRoute::Direct;
}

// Accessed only under the device lock and only with MC3_RENDER_AUDIT=1.
struct InlineAudit {
    std::array<uint64_t, size_t(InlineRoute::Count)> reasons{};
    std::array<uint64_t, kInlineSites.size()> sites{};
    uint64_t vertices = 0, words = 0;
    uint64_t nativeLocks = 0, writeLocks = 0, waitLocks = 0, referenceLocks = 0, fallbackLocks = 0;
    std::ofstream out;

    void Record(InlineRoute route, InlineReservation reservation, const NativeInline& draw) {
        ++reasons[size_t(route)];
        if (route != InlineRoute::Direct) return;
        ++sites[reservation.site];
        vertices += draw.count;
        words += draw.count * draw.stride / 4;
    }

    void EndFrame(const std::filesystem::path& dir, uint64_t frame) {
        if (frame != 1 && frame % 120) return;
        if (!out.is_open()) {
            if (dir.empty()) return;
            out.open(dir / "inline.tsv");
            if (!out.is_open()) return;
            out << "frame\tnative\tvertices\tvertex_words\tfallback\treference\tcaller\trange\tshape\tlayout\tinvalid_end";
            out << "\tnative_locks\twrite_locks\twait_locks\treference_locks\tfallback_locks";
            for (const auto& site : kInlineSites) out << "\tfrom_" << std::hex << site.beginReturn;
            out << std::dec << '\n';
        }
        uint64_t fallback = 0;
        for (size_t i = size_t(InlineRoute::Reference); i < size_t(InlineRoute::InvalidEnd); ++i)
            fallback += reasons[i];
        out << frame << '\t' << reasons[0] << '\t' << vertices << '\t' << words << '\t' << fallback;
        for (size_t i = 1; i < reasons.size(); ++i) out << '\t' << reasons[i];
        out << '\t' << nativeLocks << '\t' << writeLocks << '\t' << waitLocks << '\t'
            << referenceLocks << '\t' << fallbackLocks;
        for (const auto n : sites) out << '\t' << n;
        out << std::endl;
    }
};
}  // namespace gpu::mc3pc
