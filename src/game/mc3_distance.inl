#include <algorithm>
#include <cmath>

// 19BF50 builds the prop list for pass 1. Its outer spiral uses the largest
// resource cull_dist, then it checks cells and individual bounding spheres.
// Scale all three tests together. Leave the 512-entry cap and frustum intact.
namespace mc3_distance {
static thread_local float factor = 1.f;
}

X86_EXTERN_FUNC(__imp__sub_0019BF50);
X86_FUNC(sub_0019BF50) {
    const auto manager = ctx.ecx;
    const auto world = X86_MEM32(0x557ed0);
    if (mc3::distance == 100 || mc3_distance::factor != 1.f ||
        !world || X86_MEM32(world + 4) != 2 || X86_MEM32(ctx.esp + 4) != 1 ||
        !manager || manager != X86_MEM32(0x4cb6e4) || manager > 0xffffcfc0u) {
        __imp__sub_0019BF50(ctx, base);
        return;
    }
    const float range = X86_MEMF32(manager + 0x303c);
    const float cell = X86_MEMF32(0x4b01a4);
    if (!(range > 0 && cell > 0 && range / cell < 128.f)) {
        __imp__sub_0019BF50(ctx, base);
        return;
    }
    mc3_distance::factor = float(std::clamp(mc3::distance, 50u, 200u)) / 100.f;
    const float scaled = range * mc3_distance::factor;
    X86_MEMF32(manager + 0x303c) = scaled;
    __imp__sub_0019BF50(ctx, base);
    mc3_distance::factor = 1.f;
    if (manager == X86_MEM32(0x4cb6e4) && X86_MEMF32(manager + 0x303c) == scaled)
        X86_MEMF32(manager + 0x303c) = range;
}

X86_EXTERN_FUNC(__imp__sub_001A2C70);
X86_FUNC(sub_001A2C70) {
    const auto sp = ctx.esp;
    const float factor = mc3_distance::factor;
    if (factor == 1.f || (X86_MEM32(sp) != 0x19c1aau && X86_MEM32(sp) != 0x19a861u)) {
        __imp__sub_001A2C70(ctx, base);
        return;
    }
    // Both distance outputs are temporary stack locals. The cell test
    // subtracts one grid width, the prop test subtracts the sphere radius.
    const float margin = X86_MEM32(sp) == 0x19c1aau
        ? X86_MEMF32(0x4b01a4) : X86_MEMF32(X86_MEM32(sp + 4) + 12);
    const auto out = X86_MEM32(sp + 8);
    __imp__sub_001A2C70(ctx, base);
    const float depth = X86_MEMF32(out);
    if (std::isfinite(depth) && margin >= 0 && std::abs(depth) > margin) {
        const float adjusted = margin + (std::abs(depth) - margin) / factor;
        if (std::isfinite(adjusted)) X86_MEMF32(out) = std::copysign(adjusted, depth);
    }
}
