#pragma once
#include "gpu/mc3/remaster/WorldAxes.h"
#include "gpu/mc3/remaster/CascadeLayout.h"
#include "gpu/mc3/remaster/ShadowGeometry.h"

namespace gpu::mc3pc {

// Camera-relative matrices are shared by receiver and depth shaders.
// Directional slices are stabilized in absolute world space.
struct ShadowView {
    ShadowProjector projector;
    float origin[3]{}, range = 0;

    static float Dot(const float* a, const float* b) noexcept {
        return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    }
    static void Cross(const float* a, const float* b, float* c) noexcept {
        c[0] = a[1]*b[2] - a[2]*b[1];
        c[1] = a[2]*b[0] - a[0]*b[2];
        c[2] = a[0]*b[1] - a[1]*b[0];
    }
    static bool Unit(float* v) noexcept {
        const float d2 = Dot(v,v);
        if (!(d2 > 0.000001f) || !std::isfinite(d2)) return false;
        const float scale = 1.f/std::sqrt(d2);
        for (int i=0; i<3; ++i) v[i] *= scale;
        return true;
    }
    static void Row(float* dst, const float* axis, const float* start, float scale) noexcept {
        for (int i=0; i<3; ++i) dst[i] = axis[i]*scale;
        dst[3] = -Dot(dst,start);
    }
    bool Perspective(const float* source, const float* axis, const float* up,
                     float horizontal, float vertical, float farPlane, float nearPlane = .29f) noexcept {
        if (!(farPlane > nearPlane && nearPlane > 0 && horizontal > .05f && vertical > .05f)) return false;
        float z[] = {axis[0], axis[1], axis[2]}, x[3], y[3];
        if (!Unit(z)) return false;
        Cross(up, z, x);
        if (!Unit(x)) return false;
        Cross(z, x, y);
        const float a = farPlane / (farPlane-nearPlane);
        auto& m = projector.rows;
        Row(m[0],x,source,1.f/horizontal);
        Row(m[1],y,source,1.f/vertical);
        Row(m[2],z,source,a);
        m[2][3] -= nearPlane*a;
        Row(m[3],z,source,1.f);
        for (int i=0; i<3; ++i) origin[i] = source[i];
        range = farPlane;
        return true;
    }
    // Sun/moon shadows are centred on the street in front of the camera.
    // Quantise the origin along the two world axes of the map so that a
    // sub-texel displacement of the camera cannot shimmer on parked cars.
    bool Directional(const WorldAxes& axes, unsigned size, float* toSource, const float* direction,
                     const csm::Slice& slice) noexcept {
        if (!axes.Valid()) return false;
        const float halfWidth = slice.radius;
        const float depth = slice.depth;
        if(!size || !(halfWidth>0.f && depth>2*halfWidth))return false;
        const float light[] = {-0.42f, -0.78f, 0.46f};
        const float worldUp[] = {0,1,0};
        float z[3],x[3],y[3],up[3];
        axes.ToView(direction ? direction : light, z, 0);
        axes.ToView(worldUp, up, 0);
        if (!Unit(z)) return false;
        Cross(up,z,x);
        if (!Unit(x)) return false;
        Cross(z,x,y);
        const auto* centre = slice.centre;
        float camera[3]{};
        const float zero[3]{};
        axes.ToView(zero, camera);
        auto& m = projector.rows;
        Row(m[0],x,centre,1.f/halfWidth);
        Row(m[1],y,centre,1.f/halfWidth);
        Row(m[2],z,centre,1.f/depth);
        m[2][3] += (depth-halfWidth-2.f)/depth;
        m[3][0] = m[3][1] = m[3][2] = 0;
        m[3][3] = 1;
        for (int i=0; i<2; ++i) {
            const float units = size*0.5f;
            const float offset = (Dot(m[i],camera) + m[i][3])*units;
            m[i][3] += (std::round(offset)-offset)/units;
        }
        for (int i=0; i<3; ++i) {
            toSource[i] = -z[i];
            origin[i] = centre[i];
        }
        range = depth;
        return true;
    }
    // Each tile keeps its frustum for all caster submissions. Compute
    // the same plane lengths once per tile for the sphere test.
    float nearLength{}, farLength{}, sideLength[2]{};

    void CacheCullingPlanes() noexcept {
        const auto& m = projector.rows;
        nearLength = std::sqrt(Dot(m[2],m[2]));
        float farNormal[3];
        for (int i=0; i<3; ++i) farNormal[i] = m[3][i]-m[2][i];
        farLength = std::sqrt(Dot(farNormal,farNormal));
        const float wLength = Dot(m[3],m[3]);
        for (int i=0; i<2; ++i)
            sideLength[i] = std::sqrt(Dot(m[i],m[i]) + wLength);
    }

    bool Contains(const ShadowDraw& draw) const noexcept {
        const auto& m = projector.rows;
        const float* p = draw.center;
        auto plane = [p,&m](int j) { return Dot(m[j],p)+m[j][3]; };
        const float w = plane(3);
        const float z = plane(2);
        const float r = draw.radius;
        if (z < -r*nearLength || z-w > r*farLength) return false;
        for (int i=0; i<2; ++i) {
            if (std::abs(plane(i)) > w + r*sideLength[i]) return false;
        }
        return true;
    }
};

} // namespace gpu::mc3pc
