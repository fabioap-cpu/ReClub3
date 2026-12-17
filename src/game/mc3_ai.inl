#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

X86_EXTERN_FUNC(__imp__sub_001E3260);
X86_EXTERN_FUNC(__imp__sub_001E3310);
X86_EXTERN_FUNC(__imp__sub_001E4190);
X86_EXTERN_FUNC(__imp__sub_001E4200);
X86_EXTERN_FUNC(__imp__sub_001EB540);
X86_EXTERN_FUNC(__imp__sub_001E3E40);
X86_EXTERN_FUNC(__imp__sub_001E3F90);
X86_EXTERN_FUNC(__imp__sub_0027F030);

namespace mc3_ai {
static thread_local float excess = 0.f;

static unsigned percent(uint8_t* base) {
    const auto value = std::clamp(mc3::aiDifficulty, 10u, 300u);
    if (value == 100) return 100;
    const auto race = X86_MEM32(0x53f2e0);
    return race && race + 0x108u > race && !X86_MEM8(race + 0x108) ? value : 100u;
}

// Extra tuning calls return through the guest x87 stack. Keep the retail
// caller's return registers and FPU stack intact while sharing guest memory.
static void tune(X86Context ctx, uint8_t* base, uint32_t obj, float value,
                 uint32_t ret, X86Func* func) {
    if (!(value > 0.f) || !std::isfinite(value) || !obj) return;
    ctx.ecx = obj;
    X86_PUSH32(std::bit_cast<uint32_t>(value));
    X86_PUSH32(ret);
    func(ctx, base);
}
}

// Race initialization computes the base ratio from the active event.
X86_FUNC(sub_001E4190) {
    const unsigned difficulty = mc3_ai::percent(base);
    const auto obj = ctx.ecx;
    mc3_ai::excess = 0.f;
    float ratio = 0.f;
    if (difficulty != 100 && obj) {
        const auto manager = X86_MEM32(0x557f0c);
        if (manager && X86_MEM32(manager + 12)) {
            X86Context lookup = ctx;
            lookup.ecx = X86_MEM32(manager + 12);
            lookup.esp -= 4;
            X86_MEM32(lookup.esp) = 0x1e41a2;
            __imp__sub_0027F030(lookup, base);
            if (lookup.eax && lookup.eax <= 0xffffffe4u) {
                const float divisor = X86_MEMF32(lookup.eax + 0x18);
                if (divisor > 0.f && std::isfinite(divisor))
                    ratio = X86_MEMF32(lookup.eax + 0x14) / divisor;
            }
        }
    }
    __imp__sub_001E4190(ctx, base);
    if (difficulty != 100)
        mc3_ai::tune(ctx, base, obj, ratio * (float(difficulty) / 100.f), 0x1e41ba, __imp__sub_001E3E40);
}

X86_FUNC(sub_001E4200) {
    const unsigned difficulty = mc3_ai::percent(base);
    const auto obj = ctx.ecx;
    const float value = X86_MEMF32(ctx.esp + 4);
    __imp__sub_001E4200(ctx, base);
    if (difficulty != 100)
        mc3_ai::tune(ctx, base, obj, value * (float(difficulty) / 100.f), 0x1e4210, __imp__sub_001E3F90);
}

X86_FUNC(sub_001E3260) {
    const unsigned difficulty = mc3_ai::percent(base);
    if (difficulty == 100 || !ctx.ecx) {
        __imp__sub_001E3260(ctx, base);
        return;
    }
    const auto addr = ctx.ecx + 0x3c;
    const float initial = X86_MEMF32(addr);
    if (!(initial >= 0.f && initial <= 1.f)) {
        __imp__sub_001E3260(ctx, base);
        return;
    }
    const auto input = X86_MEM32(ctx.esp + 4);
    const auto output = X86_MEM32(ctx.esp + 8);
    const float factor = float(difficulty) / 100.f;
    const float weight = initial * X86_MEMF32(input + 0x1c);
    const float scaled = initial * factor;
    X86_MEMF32(addr) = scaled;
    __imp__sub_001E3260(ctx, base);
    if (X86_MEM32(addr) == std::bit_cast<uint32_t>(scaled)) X86_MEMF32(addr) = initial;
    if (difficulty > 100) {
        const float difference = X86_MEMF32(output) - X86_MEMF32(output + 16);
        const float gap = std::max(0.f, difference);
        X86_MEMF32(output + 16) += gap * std::min(1.f, 2.f * (factor - 1.f));
        const float amount = 2.f * (weight * factor);
        mc3_ai::excess = std::isfinite(amount) ? std::max(0.f, amount - 1.f) : 0.f;
    }
}

X86_FUNC(sub_001E3310) {
    if (mc3_ai::percent(base) <= 100) {
        __imp__sub_001E3310(ctx, base);
        return;
    }
    const auto input = X86_MEM32(ctx.esp + 4);
    const auto output = X86_MEM32(ctx.esp + 8);
    if (input != output) std::memmove(base + output, base + input, 0x68);
    ctx.eax = output;
    ctx.esp += 12;
}

// Restrict the extra speed factor to vehicles listed in the opponent pool.
X86_FUNC(sub_001EB540) {
    const auto difficulty = mc3_ai::percent(base);
    const auto driver = ctx.ecx;
    if (difficulty > 100 && driver) {
        const auto pool = X86_MEM32(0x534074);
        if (pool && X86_MEM32(pool + 8)) {
            const auto count = std::clamp(int32_t(X86_MEM32(pool)), 0, 32);
            auto entry = X86_MEM32(pool + 8);
            for (int i = 0; i < count; ++i, entry += 0x43c) {
                if (X86_MEM32(entry + 0x5c) != driver) continue;
                const auto car = X86_MEM32(driver + 12);
                auto target = car;
                for (auto off : {0x20, 8, 0x10}) {
                    if (!target) break;
                    target = X86_MEM32(target + off);
                }
                if (!target) break;
                const float delta = X86_MEMF32(driver + 0x20);
                float boost = 1.f;
                if (delta <= 0.f && X86_MEMF32(car + 0xcc) > X86_MEMF32(driver + 0x74)) {
                    const float start = X86_MEMF32(driver + 0x84);
                    const float end = X86_MEMF32(driver + 0x88);
                    const float x = std::clamp((-start - delta) / (end - start), 0.f, 1.f);
                    if (std::isfinite(x)) boost += 0.5f * (x * mc3_ai::excess);
                }
                X86_MEMF32(target + 0x20) = boost * (1.f + (float(difficulty) / 100.f - 1.f) * 0.25f);
                break;
            }
        }
    }
    __imp__sub_001EB540(ctx, base);
}
