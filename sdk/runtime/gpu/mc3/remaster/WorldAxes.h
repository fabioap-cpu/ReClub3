#pragma once

#include <cmath>

namespace gpu::mc3pc {

// The road pattern and persistent lamp positions live in metres. Invert
// the game's rigid world-to-camera matrix. A reflection capture, garage
// turntable or HUD may have no useful world camera, so validate the basis.
struct WorldAxes {
    float x[4]{}, z[4]{}, y[4]{};

    bool Valid() const noexcept {
        return x[0]*x[0] + x[1]*x[1] + x[2]*x[2] > 0.95f;
    }

    // The title looks down -Z. All lighting and shadow vectors use +Z.
    void ToWorld(const float* view, float* world, float w = 1.f) const noexcept {
        auto apply = [&](const float* axis) {
            return axis[0]*view[0] + axis[1]*view[1] - axis[2]*view[2] + w*axis[3];
        };
        world[0] = apply(x);
        world[1] = apply(y);
        world[2] = apply(z);
    }
    void ToView(const float* world, float* view, float w = 1.f) const noexcept {
        const float u = world[0] - w*x[3], v = world[1] - w*y[3], t = world[2] - w*z[3];
        for (int i = 0; i < 3; ++i) view[i] = u*x[i] + v*y[i] + t*z[i];
        view[2] = -view[2];
    }

    static WorldAxes FromView(const float* v) noexcept {
        auto rowDot = [v](int a, int b) {
            return v[a]*v[b] + v[a+1]*v[b+1] + v[a+2]*v[b+2];
        };
        for (int i = 0; i < 16; ++i) if (!std::isfinite(v[i])) return {};
        if (std::abs(v[15]-1) > 0.0001f) return {};
        for (int i = 0; i < 12; i += 4) {
            if (std::abs(rowDot(i,i)-1) > 0.01f || std::abs(v[i+3]) > 0.001f) return {};
            for (int j = 0; j < i; j += 4) if (std::abs(rowDot(i,j)) > 0.01f) return {};
        }
        return {{v[0], v[1], v[2], -rowDot(0,12)}, {v[8], v[9], v[10], -rowDot(8,12)},
                {v[4], v[5], v[6], -rowDot(4,12)}};
    }
};
static_assert(sizeof(WorldAxes) == 48);

} // namespace gpu::mc3pc
