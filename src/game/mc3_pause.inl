#include <chrono>
#include <bit>

// The paused branch at 1EDCC skips 20B6F0. Its last world delta may be
// just a few milliseconds. Give the menu its own delta/reciprocal pair
// (see 15AE69 and 20B9EC) without advancing the simulation clock.
namespace mc3_pause {
using Clock = std::chrono::steady_clock;

static void withDelta(X86Context& ctx, uint8_t* base, float dt,
                      void (*run)(X86Context&, uint8_t*)) {
    const uint32_t savedDt = X86_MEM32(0x4b2d48);
    const uint32_t savedHz = X86_MEM32(0x4b2d50);
    const uint32_t savedRaw = X86_MEM32(0x4b2d70);
    const uint32_t savedScaled = X86_MEM32(0x4b2d4c);
    const auto delta = std::bit_cast<uint32_t>(dt);
    const auto hz = std::bit_cast<uint32_t>(1.f / dt);
    X86_MEM32(0x4b2d48) = delta;
    X86_MEM32(0x4b2d50) = hz;
    X86_MEM32(0x4b2d70) = X86_MEM32(0x4b2d4c) = delta;
    run(ctx, base);
    if(X86_MEM32(0x4b2d70)==delta)X86_MEM32(0x4b2d70)=savedRaw;
    if(X86_MEM32(0x4b2d4c)==delta)X86_MEM32(0x4b2d4c)=savedScaled;
    if (X86_MEM32(0x4b2d48) == delta && X86_MEM32(0x4b2d50) == hz) {
        X86_MEM32(0x4b2d48) = savedDt;
        X86_MEM32(0x4b2d50) = savedHz;
    }
}
}

X86_EXTERN_FUNC(__imp__sub_00154B10);
X86_FUNC(sub_00154B10) {
    if (X86_MEM32(ctx.esp) == 0x1efb8u) {
        // A Flash draw consumes per-frame text positions. Reusing the previous
        // update can leave the confirmation shadow one text block too low.
        static thread_local mc3_pause::Clock::time_point last{};
        mc3::pausePressed=false;
        if(!mc3::paused){
            last={};
        }else{
            const auto now=mc3_pause::Clock::now();
            const auto dt=std::chrono::duration<float>(now-last).count();
            last=now;
            const float fallback=app::Get().fps_cap==30?1.f/30.f:1.f/60.f;
            mc3_pause::withDelta(ctx,base,dt>=.001f && dt<.1f?dt:fallback,__imp__sub_00154B10);
            return;
        }
    }
    __imp__sub_00154B10(ctx, base);
}

// The mode-2 UI draws separately at 1F851, after the menu update.
X86_EXTERN_FUNC(__imp__sub_00154B20);
X86_FUNC(sub_00154B20) {
    if (X86_MEM32(ctx.esp) == 0x1f856u) {
        static thread_local mc3_pause::Clock::time_point last{};
        if (!mc3::paused) {
            last = {};
        } else {
            const auto now = mc3_pause::Clock::now();
            const auto dt = std::chrono::duration<float>(now - last).count();
            last = now;
            const float fallback = app::Get().fps_cap == 30 ? 1.f / 30.f : 1.f / 60.f;
            mc3_pause::withDelta(ctx, base, dt >= .001f && dt < .1f ? dt : fallback, __imp__sub_00154B20);
            return;
        }
    }
    __imp__sub_00154B20(ctx, base);
}

// The paused camera is updated before the Flash UI. Its orbit and damping
// use the raw frame duration, which the paused branch never recomputes.
X86_EXTERN_FUNC(__imp__sub_002BDEC0);
X86_FUNC(sub_002BDEC0){
    static thread_local mc3_pause::Clock::time_point last{};
    if(X86_MEM32(ctx.esp)!=0x1ee99 || !mc3::paused){
        last={};
        return __imp__sub_002BDEC0(ctx,base);
    }
    const auto now=mc3_pause::Clock::now();
    const float dt=std::chrono::duration<float>(now-last).count();
    last=now;
    const float fallback=app::Get().fps_cap==30?1.f/30.f:1.f/60.f;
    mc3_pause::withDelta(ctx,base,dt>=.001f && dt<.1f?dt:fallback,__imp__sub_002BDEC0);
}
