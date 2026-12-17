#pragma once
#include <atomic>
#include <cstdint>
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
inline uint32_t variable=1,aa=0,blur=100,streak=100,texture=1,reflection=1;
}


namespace mc3 { void MenuTick(uint8_t*); }
