#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gpu::mc3pc::csm {
// Four shadow cascades share an atlas with the three street light
// projectors and two headlamp projectors. All bounds below are in texels.
struct Region { unsigned x,y,size; };
inline constexpr unsigned unit=1024, width=4*unit, height=3*unit;
inline constexpr Region regions[]={
    {0,0,2*unit}, {2*unit,0,unit}, {3*unit,0,unit},
    {2*unit,unit,unit}, {3*unit,unit,unit}, {3*unit,2*unit,unit},
    {0,2*unit,unit},{unit,2*unit,unit},{2*unit,2*unit,unit}
};
inline constexpr unsigned count=4, total=9;
inline constexpr unsigned tiles[count]={0,6,7,8};
inline constexpr float ends[count]={14.f,42.f,112.f,280.f};
inline constexpr float overlap=.18f;
constexpr bool disjoint() {
    for(unsigned i=0;i<total;++i) {
        const auto a=regions[i];
        if(!a.size || a.x+a.size>width || a.y+a.size>height) return false;
        for(unsigned j=0;j<i;++j) {
            const auto b=regions[j];
            if(a.x<b.x+b.size && b.x<a.x+a.size && a.y<b.y+b.size && b.y<a.y+a.size)return false;
        }
    }
    return true;
}
static_assert(disjoint());

struct Slice {
    float centre[3]{};
    float radius=0, depth=0, nearZ=0, farZ=0, texel=0;
};

// Fit a sphere to the eight actual frustum corners, including off-axis
// projection. Its radius is invariant under rotation of the view. Leave
// room for the previous span's blend zone and for four edge taps.
inline bool fit(const float* rays,unsigned cascade,Slice& out) noexcept {
    if(cascade>=count || !(rays[0]>0 && rays[1]<0))return false;
    for(unsigned i=0;i<4;++i)if(!std::isfinite(rays[i]) || std::abs(rays[i])>10.f)return false;
    Slice s;
    s.nearZ=cascade ? ends[cascade-1]*(1-overlap)-.15f : 0;
    s.farZ=ends[cascade];
    const float hx=rays[0]*.5f,hy=rays[1]*.5f;
    s.centre[2]=std::min(s.farZ,(s.nearZ+s.farZ)*.5f*(1+hx*hx+hy*hy));
    s.centre[0]=(rays[2]+hx)*s.centre[2];
    s.centre[1]=(rays[3]+hy)*s.centre[2];
    float rr=0;
    for(unsigned n=0;n<8;++n){
        const float z=n&4 ? s.farZ : s.nearZ;
        const float x=(rays[2]+(n&1?rays[0]:0))*z-s.centre[0];
        const float y=(rays[3]+(n&2?rays[1]:0))*z-s.centre[1];
        const float dz=z-s.centre[2];
        rr=std::max(rr,x*x+y*y+dz*dz);
    }
    s.radius=std::ceil(std::sqrt(rr)*1.02f*4.f)*.25f;
    s.depth=2*s.radius + 130.f;  // towers upstream of the camera slice
    s.texel=2*s.radius/float(regions[tiles[cascade]].size);
    out=s;
    return s.radius>0;
}
}
