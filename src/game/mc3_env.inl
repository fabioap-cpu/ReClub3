// The render thread snapshots surface headers, but Surface::data stays
// unchanged. Publish the raw Xbox Data field, without virtual translation.
#include "kernel/memory.h"
#include <atomic>

namespace mc3 {
inline void PublishEnv(uint8_t* base, uint32_t obj) {
    auto readable = [](uint32_t p, uint32_t length) {
        return p >= 0x10000 && (p & 3u) == 0 &&
               p <= UINT32_MAX - (length - 1) &&
               mem::IsCommitted(p) && mem::IsCommitted(p + length - 1);
    };
    auto data = [&](uint32_t texture) -> uint32_t {
        // 0x453EA0 vtable slot +0x10: 0xE40D2 and 0xE40D8 pass the
        // surfaces at +0x1C to D3DDevice_SetRenderTarget (0x411740).
        if (!readable(texture, 0x20)) return 0;
        const uint32_t surface = X86_MEM32(texture + 0x1c);
        if (!readable(surface, 0x14)) return 0;
        return X86_MEM32(surface + 4); // xdk/d3d8.cpp SurfaceOf
    };

    uint32_t color = 0, depth = 0;
    if (base && readable(obj, 0x30) && X86_MEM32(obj) == 0x4a1f4c &&
        X86_MEM32(obj + 0x20) == 256 && X86_MEM32(obj + 0x24) == 256) {
        // 0x332C08 EnvMap Color, 0x332C32 EnvMap Depth.
        color = data(X86_MEM32(obj + 0x28));
        depth = data(X86_MEM32(obj + 0x2c));
    }
    // Reject incomplete pairs before publishing either address.
    if (!color || !depth || color == depth) color = depth = 0;
    envDepth.store(depth, std::memory_order_relaxed);
    envColor.store(color, std::memory_order_release);
}
} // namespace mc3
