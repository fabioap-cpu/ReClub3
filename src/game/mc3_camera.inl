#include <algorithm>
#include <bit>
#include <cmath>

namespace {
// Keep any new camera value written by the guest during the call.
static void mc3WithFov(X86Context& ctx, uint8_t* base, uint32_t address, float value,
                       void (*run)(X86Context&, uint8_t*)) {
    const uint32_t original = X86_MEM32(address);
    const auto replacement = std::bit_cast<uint32_t>(value);
    if (original == replacement || !std::isfinite(value)) {
        run(ctx, base);
        return;
    }
    X86_MEM32(address) = replacement;
    run(ctx, base);
    if (X86_MEM32(address) == replacement)
        X86_MEM32(address) = original;
}
}

// The projection reads the active camera's angle in degrees.
X86_EXTERN_FUNC(__imp__sub_00138750);
X86_FUNC(sub_00138750) {
    const uint32_t camera = X86_MEM32(ctx.ecx + 0x2c);
    if (camera && camera <= 0xffffff78u) {
        const float angle = X86_MEMF32(camera + 0x84);
        if (std::isfinite(angle)) {
            const float offset = float(std::min(mc3::fov, 60u)) - 20.f;
            mc3WithFov(ctx, base, camera + 0x84, std::clamp(angle + offset, 5.f, 150.f),
                       __imp__sub_00138750);
            return;
        }
    }
    __imp__sub_00138750(ctx, base);
}

// Scale only the difference between the normal and high-speed angles.
// The guest still computes the speed response and writes the final angle.
X86_EXTERN_FUNC(__imp__sub_002CF760);
X86_FUNC(sub_002CF760) {
    const uint32_t percent = std::min(mc3::speedFov, 300u);
    if (percent != 100 && ctx.ecx && ctx.ecx <= 0xfffffda4u) {
        const float normal = X86_MEMF32(ctx.ecx + 0x254);
        const float fast = X86_MEMF32(ctx.ecx + 0x258);
        const float scaled = normal + (fast - normal) * (float(percent) / 100.f);
        mc3WithFov(ctx, base, ctx.ecx + 0x258, scaled, __imp__sub_002CF760);
        return;
    }
    __imp__sub_002CF760(ctx, base);
}