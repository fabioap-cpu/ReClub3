#include "kernel/memory.h"
#include <algorithm>
#include <cmath>

namespace mc3 {
namespace {
// Read the active player's speed on the guest thread. Only publish the
// numeric result, so the renderer never follows pointers during scene changes.
int readDigitalSpeed(uint8_t* base) {
    if (!base || !speedometer || paused.load(std::memory_order_relaxed)) return -1;
    auto readable = [](uint32_t p, uint32_t offset, uint32_t size = 4) {
        const uint64_t start = uint64_t(p) + offset;
        const uint64_t end = start + size - 1;
        return p >= 0x1000 && end <= UINT32_MAX &&
               mem::IsCommitted(uint32_t(start)) && mem::IsCommitted(uint32_t(end));
    };
    if (!readable(0x557ed0, 0) || !readable(0x53f2e0, 0) ||
        !readable(0x558814, 0) || !readable(0x559700, 0, 1) || X86_MEM8(0x559700)) return -1;
    const auto world = X86_MEM32(0x557ed0);
    if (!readable(world, 4, 8) || X86_MEM32(world + 4) != 2 || X86_MEM16(world + 8)) return -1;
    const auto race = X86_MEM32(0x53f2e0);
    if (!readable(race, 0x108)) return -1;
    uint32_t player = 0;
    if (X86_MEM8(race + 0x108)) {
        if (!readable(race, 0x3d8)) return -1;
        player = X86_MEM32(race + 0x3d8);
    }
    const auto pool = X86_MEM32(0x558814);
    if (!readable(pool, 0x28)) return -1;
    const auto count = X86_MEM32(pool + 0x28);
    if (count < 1 || count > 8 || player >= count || !readable(pool, 8 + player * 4)) return -1;
    const auto slot = X86_MEM32(pool + 8 + player * 4);
    if (!readable(slot, 0x14)) return -1;
    const auto component = X86_MEM32(slot + 0x14);
    if (!readable(component, 8)) return -1;
    const auto vehicle = X86_MEM32(component + 8);
    if (!readable(vehicle, 0xb0)) return -1;
    float speed = std::fabs(X86_MEMF32(vehicle + 0xb0));
    if (!std::isfinite(speed)) return -1;
    bool metric = speedUnits == 2;
    if (speedUnits != 1 && speedUnits != 2) {
        if (!readable(0x53f2cc, 0)) return -1;
        const auto preference = X86_MEM32(0x53f2cc);
        if (preference >= 7) return -1;
        metric = preference != 0;
    }
    speed *= 2.237f;
    if (metric) speed *= 1.609344f;
    return int(std::clamp(std::round(speed), 0.f, 999.f)) + (metric ? 1000 : 0);
}
}

void SampleSpeed(uint8_t* base) {
    speedSample.store(readDigitalSpeed(base), std::memory_order_relaxed);
}
}
