// Xbox world-update wrapper. Reference RVAs 2C576F, 2C59D7 and 2C5AE8.
// Only garage states 2 and 3 consume one wall-time tick per update.
// The caller advances its fixed-step clock before entering this wrapper.
static bool garageExit(X86Context& ctx, uint8_t* base,
                       void (*run)(X86Context&, uint8_t*)) {
    using Timer = std::chrono::steady_clock;
    static thread_local Timer::time_point previous{};
    const auto now = Timer::now();
    const auto last = previous;
    previous = now;
    const auto world = X86_MEM32(0x557ed0);
    if (!world || X86_MEM32(world + 4) != 5 || X86_MEM8(world + 10) ||
        !X86_MEM32(0x53f2e0) || X86_MEM32(0x534770) != 1 ||
        (X86_MEM32(0x534ac4) && X86_MEM8(0x534a9c))) return false;

    const auto garage = X86_MEM32(0x50f12c);
    if (!garage || garage > 0xfffff8c8u ||
        (X86_MEM32(garage + 0x734) & ~1u) != 2u) return false;

    const uint32_t oldStep = X86_MEM32(0x4b2d58);
    const float step = std::bit_cast<float>(oldStep);
    if (!(step >= 0.001f && step <= 0.1f)) return false;
    const float elapsed = last == Timer::time_point{} ? step :
        std::chrono::duration<float>(now - last).count();
    const auto newStep = std::bit_cast<uint32_t>(
        std::clamp(elapsed, 1.f / 480.f, 0.1f));
    const uint32_t oldScale = X86_MEM32(0x4b2d6c);
    const float multiplier = std::clamp(mc3::garageSpeed, 10u, 100u) / 100.f;
    const auto newScale = std::bit_cast<uint32_t>(
        std::bit_cast<float>(oldScale) * multiplier);

    X86_MEM32(0x4b2d6c) = newScale;
    X86_MEM32(0x4b2d58) = newStep;
    run(ctx, base);
    // Keep clock changes made by the guest during a state transition.
    if (X86_MEM32(0x4b2d6c) == newScale) X86_MEM32(0x4b2d6c) = oldScale;
    if (X86_MEM32(0x4b2d58) == newStep) X86_MEM32(0x4b2d58) = oldStep;
    return true;
}
