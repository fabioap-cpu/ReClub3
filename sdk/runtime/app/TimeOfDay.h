#pragma once
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace mc3 {
// This is an art-direction clock. No host time, input or settings are written
// to the game's timers. Only one publisher (the game thread) drives it.
class TimeOfDay {
public:
    using Timer = std::chrono::steady_clock;
    enum Mode : uint32_t { Original, Fixed, Cycle };
    enum Action : unsigned { NextMode = 1, Earlier, Later, Noon, PreviousMode, HourBack, HourForward,
                             MinuteBack, MinuteForward, ShorterDay, LongerDay };
    static constexpr uint32_t periods[] = {1, 2, 5, 10, 15, 20, 30, 45, 60, 90, 120, 180, 240, 360, 720, 1440};
    static constexpr uint32_t dayMinutes = 24 * 60;
    // The chosen start time persists. The live cycle phase never writes to disk.
    uint32_t mode = Original, minutes = 720, periodMinutes = 30;

    void configure() noexcept {
        if (mode > Cycle) mode = Original;
        if (minutes >= dayMinutes) minutes = 720;
        if (!periodMinutes || periodMinutes > dayMinutes) periodMinutes = 30;
        phase_ = double(minutes);
        started_ = running_ = false;
    }
    void advance(Timer::time_point now, bool run) noexcept {
        if (started_ && running_ && run && now > last_) {
            const double elapsed = std::chrono::duration<double>(now - last_).count();
            phase_ = std::fmod(phase_ + elapsed * (24.0 / periodMinutes), double(dayMinutes));
        }
        last_ = now;
        started_ = true;
        running_ = run && mode == Cycle;
    }
    uint32_t displayedMinutes() const noexcept {
        return mode == Cycle ? uint32_t(phase_ + 1.e-8) % dayMinutes : minutes;
    }
    // Zero retains the environment authored by AGE. All other values encode
    // the local solar time in milliseconds plus one, including 00:00:00.
    uint32_t sample(bool remaster) const noexcept {
        if (!remaster || mode == Original) return 0;
        const double value = mode == Cycle ? phase_ : double(minutes);
        return (uint32_t(value * 60000.0 + 1.e-5) % 86400000u) + 1u;
    }
    void adjust(Action key) noexcept {
        if (key == ShorterDay || key == LongerDay) {
            uint32_t choice = key == LongerDay ? periods[0] : dayMinutes;
            for (const auto period : periods) {
                if (key == LongerDay && period > periodMinutes) { choice = period; break; }
                if (key == ShorterDay && period < periodMinutes) choice = period;
            }
            periodMinutes = choice;
            return;
        }
        if (key == PreviousMode || key == NextMode) {
            if (mode == Cycle) minutes = displayedMinutes();
            mode = (mode + (key == NextMode ? 1 : 2)) % 3;
        } else if (key == Noon) {
            minutes = 720;
            mode = Fixed;
        } else {
            const int delta = key == Earlier ? -15 : key == Later ? 15 :
                              key == HourBack ? -60 : key == HourForward ? 60 :
                              key == MinuteBack ? -1 : 1;
            minutes = (int(displayedMinutes()) + int(dayMinutes) + delta) % int(dayMinutes);
            if (mode == Original) mode = Fixed;
        }
        phase_ = double(minutes);
    }
private:
    Timer::time_point last_{};
    bool started_ = false, running_ = false;
    double phase_ = 720.0;
};

inline TimeOfDay timeOfDay;
inline std::atomic_uint solarSample{0};
// The window thread only enqueues hotkeys. The menu thread processes a burst
// in order, publishes one coherent sample and saves at most once per frame.
inline std::atomic_uint32_t timeHotkeys{0};
inline void queueTimeKey(TimeOfDay::Action action) noexcept {
    uint32_t value = timeHotkeys.load(std::memory_order_relaxed);
    while (!(value & 0xF0000000u)) {
        uint32_t next = value;
        unsigned shift = 0;
        while ((next >> shift) != 0) shift += 4;
        next |= uint32_t(action) << shift;
        if (timeHotkeys.compare_exchange_weak(value,next,std::memory_order_relaxed)) return;
    }
}
}
