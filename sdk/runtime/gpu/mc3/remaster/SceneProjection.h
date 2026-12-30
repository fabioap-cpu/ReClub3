#pragma once

#include <cmath>
#include <limits>

#include "gpu/shaders.h"

namespace gpu::mc3pc {

// Camera coordinates use positive distance along the optical axis. Both
// vectors can be copied directly to a post-processing constant buffer.
struct SceneProjection {
    // ray = float3(uv * rays.xy + rays.zw, 1), with uv measured from top left.
    float rays[4]{};
    // distance = depth.x / (storedDepth + depth.y). Near and far in .zw.
    // A zero far value denotes a projection without a finite far intercept.
    float depth[4]{};
};

// Call on a fixed-transform scene draw. The caller owns target selection and
// lifetime. The output is untouched for menus, degenerate or invalid matrices.
inline bool ReadSceneProjection(const DrawConstants& c, SceneProjection& result) noexcept {
    const auto dot = [](const float* a, const float* b) {
        return double(a[0])*b[0] + double(a[1])*b[1] + double(a[2])*b[2];
    };
    for (float v : c.wv) if (!std::isfinite(v)) return false;
    for (float v : c.wvp) if (!std::isfinite(v)) return false;
    for (float v : c.zparams) if (!std::isfinite(v)) return false;

    // DrawConstants stores transposed matrices. W contains the optical axis
    // with its translation. Orthographic overlays have no spatial W component.
    const float* w = c.wvp + 12;
    const float* z = c.wvp + 8;
    const double ww = dot(w, w);
    if (!(ww > 1e-14)) return false;
    const double direction = dot(c.wv + 8, w) < 0 ? -1.0 : 1.0;
    const auto matches = [](double actual, double expected) {
        return std::abs(actual - expected) <= 2e-6 * (1.0 + std::abs(expected));
    };
    for (unsigned j = 0; j < 4; ++j)
        if (!matches(w[j], direction*c.wv[8+j])) return false;

    // For X and Y, fit clip = focal * view + centre * W. Separating W from
    // the local axis keeps the reconstruction valid with non-uniform scale,
    // a shifted lens or a viewport already folded into the projection.
    SceneProjection out;
    for (unsigned axis = 0; axis < 2; ++axis) {
        const float* view = c.wv + axis*4;
        const float* clip = c.wvp + axis*4;
        const double vw = dot(view, w);
        const double denominator = dot(view, view) - vw*vw/ww;
        if (!(denominator > 1e-14)) return false;
        const double cw = dot(clip, w);
        const double focal = (dot(clip, view) - cw*vw/ww) / denominator;
        if (!(focal > 1e-6)) return false;
        // A centred projection can acquire a sub-ulp shift from the rounded
        // float matrix products. A large translation magnifies that residue.
        const double shift = (cw - focal*vw)/ww;
        const double centre = std::abs(shift) <= std::numeric_limits<float>::epsilon() ? 0 : shift;
        for (unsigned j = 0; j < 4; ++j)
            if (!matches(clip[j], focal*view[j] + centre*w[j])) return false;
        const double start = axis == 0 ? -1.0 : 1.0;
        out.rays[axis] = float(-2.0*start/focal);
        out.rays[axis+2] = float((start - centre)/focal);
    }

    // ReversedClip writes B/W - A. The W-buffer path already has both
    // coefficients. For Z, recover the slope before cancelling translation.
    if (c.zparams[0] != 0) {
        out.depth[0] = c.zparams[0] * (c.zparams[1] - c.zparams[2]);
        out.depth[1] = c.zparams[0];
    } else {
        const float slope = float(dot(z, w) / ww);
        for (unsigned j = 0; j < 3; ++j)
            if (!matches(z[j], double(slope)*w[j])) return false;
        out.depth[0] = float(double(slope)*w[3] - z[3]);
        out.depth[1] = (slope - 1.0f) + c.zparams[2];
    }
    if (!(out.depth[0] > 0) || !(out.depth[1] > -1)) return false;
    out.depth[2] = out.depth[0] / (1 + out.depth[1]);
    out.depth[3] = out.depth[1] > 0 ? out.depth[0] / out.depth[1] : 0;
    for (float v : out.rays) if (!std::isfinite(v)) return false;
    for (float v : out.depth) if (!std::isfinite(v)) return false;
    result = out;
    return true;
}

}  // namespace gpu::mc3pc
