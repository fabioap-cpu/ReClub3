#pragma once
#include "gpu/mc3/remaster/Grass.h"
#include "gpu/mc3/remaster/WorldAxes.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gpu::mc3pc {

// Clipped urban lawn, in AGE world metres. There is one deterministic
// candidate per stratified cell. Neither the camera nor the LOD of a
// triangle can change the root positions on a shared piece of ground.
class GrassBed {
public:
    struct Corner { float x,y,z,u,v; };
    struct Root { float x,y,z; std::uint32_t pattern; };
    static_assert(sizeof(Root)==16);
    static constexpr unsigned MaxRoots = 49152;
    static constexpr float Radius = 17.5f;
    static constexpr float Density = 17.f;

    void Clear() noexcept {
        roots_.clear();
        tested_ = clipped_ = 0;
    }
    const std::vector<Root>& Roots() const noexcept { return roots_; }
    unsigned Tested() const noexcept { return tested_; }
    unsigned Clipped() const noexcept { return clipped_; }

    static bool Lawn(TurfLayout material,float u,float v) noexcept {
        u -= std::floor(u);
        v -= std::floor(v);
        switch (material) {
            case TurfLayout::Lawn:
            case TurfLayout::Dry: return true;
            case TurfLayout::Track: return std::abs(v-.488f)>.376f;
            case TurfLayout::Verge: return v>.439f;
            case TurfLayout::Memorial:
                return std::abs(std::abs(u*256.f-128.f)-65.f)>39.f || std::abs(v*256.f-210.5f)>23.f;
            default: return false;
        }
    }

    void Triangle(const Corner& a,const Corner& b,const Corner& c,TurfLayout layout,
                  const WorldAxes& camera, const float* rays) {
        if (layout==TurfLayout::None || !camera.Valid() || !Safe(a) || !Safe(b) || !Safe(c)) return;
        const float ax=a.x-camera.x[3], az=a.z-camera.z[3];
        const float bx=b.x-a.x, bz=b.z-a.z, cx=c.x-a.x, cz=c.z-a.z;
        const float by=b.y-a.y, cy=c.y-a.y;
        const float area=bx*cz-bz*cx;
        const float ny=area*area, nx=by*cz-bz*cy, nz=bx*cy-cx*by;
        if (!(ny>.0000001f) || ny*0.55f<nx*nx+nz*nz) return;
        float x0=std::max(-Radius,ax+std::min({0.f,bx,cx}));
        float z0=std::max(-Radius,az+std::min({0.f,bz,cz}));
        float x1=std::min(Radius,ax+std::max({0.f,bx,cx}));
        float z1=std::min(Radius,az+std::max({0.f,bz,cz}));
        if (x1<=x0 || z1<=z0) return;
        if (!tested_) roots_.reserve(MaxRoots);
        ++tested_;
        // Use the same half-open edge rule on adjacent triangles regardless
        // of the triangle strip winding. Avoid a duplicate root on a seam.
        const bool positive=area>0;
        const bool ab=Owns(bx,bz)==positive, bc=Owns(cx-bx,cz-bz)==positive;
        const bool ca=Owns(-cx,-cz)==positive;
        const float inv=1.f/area;
        const int west=Cell(x0+camera.x[3]), east=Cell(x1+camera.x[3]);
        const int nearRow=Cell(z0+camera.z[3]), farRow=Cell(z1+camera.z[3]);
        const float side=std::max(std::abs(rays[2]),std::abs(rays[0]+rays[2]));
        const float high=std::max(std::abs(rays[3]),std::abs(rays[1]+rays[3]));
        for (int j=nearRow; j<=farRow; ++j) {
            for (int i=west; i<=east; ++i) {
                if (roots_.size()==MaxRoots) { ++clipped_; return; }
                const auto p=Hash(std::uint32_t(i)*0x9E3779B1u ^ std::uint32_t(j)*0xC2B2AE3Du);
                const float x=(float(i)+.08f+.84f*float(p&0xffffu)/65536.f)/Density;
                const float z=(float(j)+.08f+.84f*float(p>>16)/65536.f)/Density;
                const float dx=x-a.x, dz=z-a.z;
                const float u=(dx*cz-dz*cx)*inv;
                const float v=(bx*dz-bz*dx)*inv;
                const float w=1-u-v;
                if (u<0 || v<0 || w<0 || (!ca && u==0) || (!ab && v==0) || (!bc && w==0)) continue;
                float y=a.y+by*u+cy*v;
                const float pos[]{x,y,z};
                float view[3];
                camera.ToView(pos,view);
                const float d=view[2];
                if (d<.20f || d>Radius || std::abs(view[0])>d*side+.13f ||
                    std::abs(view[1])>d*high+.16f) continue;
                const float distance2=view[0]*view[0]+view[1]*view[1]+d*d;
                if (distance2>=Radius*Radius) continue;
                if (!Lawn(layout,a.u*w+b.u*u+c.u*v,a.v*w+b.v*u+c.v*v)) continue;
                const float cover = Growth(x,z);
                const std::uint32_t variation = Hash(p+2671u);
                // Open the sparse patches without a hard transition.
                if (float(variation>>24)/256.f > .72f+.28f*cover) continue;
                const std::uint32_t tag = (variation&0x00ffffffu) |
                    (std::uint32_t(cover*127.f)<<24) |
                    (layout==TurfLayout::Dry ? 0x80000000u : 0u);
                // Use the same fade endpoint on the CPU and GPU. A
                // staggered LOD conserves coverage over the near field
                // without a sudden line of disappearing blades.
                const float end=Radius*(.61f+.39f*float(tag&1023u)/1023.f);
                if (distance2>=end*end) continue;
                roots_.push_back({view[0],view[1],view[2],tag});
            }
        }
    }

private:
    static float Growth(float x,float z) noexcept {
        x *= 1.35f;
        z *= 1.35f;
        const int west = int(std::floor(x)), south = int(std::floor(z));
        const auto shape = [](float t) { return t*t*(3-2*t); };
        const auto field = [](int i,int j) {
            const auto code = Hash(std::uint32_t(i)*0x6945F88Bu ^ std::uint32_t(j)*0x65DAA333u);
            return float(code>>24)/255.f;
        };
        const float u = shape(x-west), v = shape(z-south);
        return std::lerp(std::lerp(field(west,south),field(west+1,south),u),
                         std::lerp(field(west,south+1),field(west+1,south+1),u),v);
    }

    static bool Safe(const Corner& a) noexcept {
        return std::abs(a.x)<32768 && std::abs(a.y)<8192 && std::abs(a.z)<32768 &&
               std::abs(a.u)<65536 && std::abs(a.v)<65536;
    }
    static bool Owns(float x,float z) noexcept { return z>0 || (z==0 && x>0); }
    static int Cell(float p) noexcept { return static_cast<int>(std::floor(p*Density)); }
    static std::uint32_t Hash(std::uint32_t x) noexcept {
        x = (x^(x>>16))*0x7feb352du;
        x = (x^(x>>15))*0x846ca68bu;
        return x^(x>>16);
    }
    unsigned tested_{}, clipped_{};
    std::vector<Root> roots_;
};

} // namespace gpu::mc3pc
