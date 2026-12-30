#pragma once
#include <atomic>
#include <cstdint>
#include "app/TimeOfDay.h"
namespace mc3 {
inline std::atomic_uint rate{30};
inline std::atomic_bool pressed{false},pausePressed{false},unlock{false},paused{false},active{false};
inline uint32_t noArcade=0,noDamage=0;
inline uint32_t fov=20,speedFov=100,wheel=0;
inline uint32_t engineFire=0,aiDifficulty=100,shaderCache=1;
inline uint32_t cruisePolice=0;
inline uint32_t distance=100;
inline std::atomic_bool graphicsActive{false};
inline std::atomic_uint envColor{0},envDepth{0};
inline std::atomic_uint reflectionLevel{1};

// The settings file and the menu run on the game thread. The renderer
// takes one snapshot at the start of the frame, even when draws are queued.
inline uint32_t style = 0;
inline std::atomic_bool remaster{false};
inline std::atomic_bool nativeExposure{false};
inline std::atomic_uint64_t retiredTrafficShadows{0};
inline std::atomic_uint shutterStrength{100};
inline constexpr uint32_t defaultVignette=65;
inline uint32_t vignette=defaultVignette;
inline std::atomic_uint vignetteStrength{defaultVignette};
inline uint32_t variable=1,aa=0,blur=100,streak=100,texture=1,reflection=1;
inline uint32_t originalBlur=100, originalStreak=100;
inline uint32_t BlurLevel() { return style ? blur : originalBlur; }
inline uint32_t StreakLevel() { return style ? streak : originalStreak; }
inline void ApplyStyle() {
    style = (style == 1) ? 1u : 0u;
    shutterStrength.store(blur,std::memory_order_relaxed);
    if(vignette>100)vignette=100;
    vignetteStrength.store(vignette,std::memory_order_relaxed);
    solarSample.store(timeOfDay.sample(style != 0),std::memory_order_relaxed);
    remaster.store(style != 0, std::memory_order_release);
}
inline void LoadGraphics() {
    timeOfDay.configure();
    ApplyStyle();
}
}


namespace mc3 { void MenuTick(uint8_t*); }
