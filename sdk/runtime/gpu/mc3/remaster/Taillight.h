#pragma once
#include <algorithm>
#include <cmath>

namespace gpu::mc3pc::taillight {

// mcGlow projects a camera-facing star half a unit in front of the
// physical socket. Restore it only if the resulting point really belongs
// to the back of a vehicle. An unrelated red highlight stays untouched.
inline float shoulder(float x, float inner, float outer) noexcept {
    const float t = std::clamp((outer-x) / (outer-inner),0.f,1.f);
    return t*t*(3.f-2.f*t);
}

inline float brakeMix(const float* colour) noexcept {
    // Measured player and traffic profiles keep B/R at 0.20 and move
    // G/R from 0.20 to 0.30. Reject low-signal and nonmatching presets.
    const float red = colour[0];
    if (!(red >= 32.f/255.f) || std::abs(colour[2]-.20f*red) > 1.5f/255.f) return 0.f;
    const float g = colour[1] - colour[2];
    if (!(g > 0) || g > .1f*red + 1.5f/255.f) return 0.f;
    return std::min(1.f,10.f*g/red);
}

template<class Light, class Vehicle>
inline float place(Light& light, const Vehicle* cars, unsigned count) noexcept {
    const auto* p = light.position;
    const float radius2 = p[0]*p[0] + p[1]*p[1] + p[2]*p[2];
    if (!count || !(radius2 > .04f && radius2 < 155.f*155.f)) return 0.f;
    const float advance = .5f/std::sqrt(radius2);
    float confidence = 0.f;
    unsigned match = 0;
    for (unsigned i=0; i<count; ++i) {
        const auto& car = cars[i];
        if (!(car.halfWidth > .12f && car.halfLength > .24f)) continue;
        const float dz = p[2]*(1+advance) - car.center[2];
        if (std::abs(dz) > car.halfLength*1.35f + car.halfWidth + 1.75f) continue;
        const float dx = p[0]*(1+advance) - car.center[0];
        const float dy = p[1]*(1+advance) - car.center[1];
        const auto local = [=](const float* axis) {
            return dx*axis[0] + dy*axis[1] + dz*axis[2];
        };
        // Bumper lenses, hatch-mounted and raised SUV lamps. Do not bind a
        // signal in front of the vehicle or one high above the rear glass.
        const float along = local(car.rear) / car.halfLength;
        if (!(along>.71f && along<1.29f)) continue;
        const float x = std::abs(local(car.right)) / car.halfWidth;
        const float h = local(car.up);
        if (!(x<1.28f && h>.22f && h<1.82f)) continue;
        const float weight = shoulder(std::abs(along-.97f),.117f,.255f) *
                             shoulder(x,.99f,1.28f) *
                             shoulder(std::abs(h-1.02f),.58f,.8f);
        if (weight > confidence) {
            match = i;
            confidence = weight;
        }
    }
    if (confidence <= 0.f) return 0.f;
    for (unsigned j=0; j<3; ++j) {
        light.position[j] *= 1.f + advance*confidence;
        light.direction[j] = cars[match].rear[j]*confidence;
    }
    return confidence*brakeMix(light.colour);
}

} // namespace gpu::mc3pc::taillight
