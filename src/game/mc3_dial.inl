#include "gpu/texture.h"
#include "kernel/memory.h"
#include <array>
#include <cstring>
#include <string>
#include <cmath>

namespace mc3_dial {
struct Box { int x,y,r,b; };
constexpr Box marks[3][11] = {
 {{27,89,35,99},{16,74,31,84},{18,54,33,64},{35,38,50,48},{57,38,77,48},{67,53,87,63},{72,71,92,81},{64,89,84,99}},
 {{27,89,34,99},{17,75,30,84},{17,60,30,69},{26,44,39,54},{44,36,62,46},{65,44,82,54},{73,59,91,69},{73,75,91,84},{65,89,83,99}},
 {{27,90,34,100},{19,78,32,87},{17,65,30,74},{21,53,34,63},{29,41,46,51},{46,36,62,46},{63,41,79,51},{69,52,87,62},{74,65,92,74},{73,78,92,87},{66,90,84,100}}
};
using Face = std::array<uint8_t,16384>;
struct Pair { Face mph, kmh; bool ready=false; };
static int spread(int n) {
    n=(n|(n<<4))&0x0f0f;
    n=(n|(n<<2))&0x3333;
    return (n|(n<<1))&0x5555;
}
static void paint(Face& face,Box b,const std::string& label,bool bottomUp) {
    constexpr uint8_t rows[][5]={
      {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
      {7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7},
      {5,5,6,5,5},{5,7,7,5,5},{1,1,2,4,4},{5,5,7,5,5}
    };
    for(int y=b.y;y<b.b;y++) for(int x=b.x;x<b.r;x++) {
        const int col=(x-b.x-1)*(4*int(label.size())-1)/(b.r-b.x-2);
        const int row=(y-b.y-1)*5/(b.b-b.y-2);
        bool lit=false;
        if(x>b.x && x<b.r-1 && y>b.y && y<b.b-1 && col%4!=3){
            const char c=label[col/4];
            const int glyph=c=='K'?10:c=='M'?11:c=='/'?12:c=='H'?13:c-'0';
            lit=(rows[glyph][row] & (4>>(col%4)))!=0;
        }
        face[spread(x)+2*spread(bottomUp?127-y:y)]=lit?255:20;
    }
}
static bool valid(uint32_t p,uint32_t n) {
    if(p<0x10000 || p>UINT32_MAX-(n-1)) return false;
    for(uint32_t i=0;i<n;i+=4096) if(!mem::IsCommitted(p+i)) return false;
    return mem::IsCommitted(p+n-1);
}
static bool update(uint8_t* base,uint32_t obj) {
    static thread_local Pair faces[6]{};
    static thread_local bool seen=false;
    const bool metric=mc3::dialUnits==2;
    if((!metric && !seen) || !valid(obj,64)) return false;
    const uint32_t tex=X86_MEM32(obj+0x38);
    if(!valid(tex,24)) return false;
    const uint32_t wrapper=X86_MEM32(tex+0x14);
    if(!valid(wrapper,12)) return false;
    const uint32_t header=X86_MEM32(wrapper+8);
    gpu::TextureDesc d{};
    if(!valid(header,20) || !gpu::Describe(header,d) || d.format!=0xb ||
       d.width!=128 || d.height!=128 || d.depth!=1 || d.linear || d.cube ||
       !valid(d.data,16384)) return false;
    auto* pixels=base+d.data;
    auto apply=[&](const Face& f){
        std::memcpy(pixels,f.data(),f.size());
        gpu::MarkDirty(header);
    };
    for(auto& f:faces) if(f.ready) {
        if(!std::memcmp(pixels,f.kmh.data(),16384)){
            if(!metric) apply(f.mph);
            return metric;
        }
        if(!std::memcmp(pixels,f.mph.data(),16384)){
            if(metric) apply(f.kmh);
            return metric;
        }
    }
    if(!metric) return false;
    // Fingerprints of the 128x128 Morton-ordered P8 levels, excluding palettes.
    // The title uploads bottom-up rows directly. Keep separate caches for
    // top-down copies so restoring one orientation cannot corrupt the other.
    constexpr uint64_t ids[]={0xd266fbd625d78bd8ULL,0x6809ba59622a3962ULL,0x78765c2ea3042882ULL,
                              0x4895e8460c2eebd4ULL,0xe45a84bb9477aa3aULL,0x4c18120f8fb6c63eULL};
    uint64_t hash=0xcbf29ce484222325ULL;
    for(int i=0;i<16384;i++) hash=(hash^pixels[i])*0x100000001b3ULL;
    for(int i=0;i<6;i++) if(hash==ids[i]){
        const bool bottomUp=i<3;
        auto& f=faces[i];
        std::memcpy(f.mph.data(),pixels,16384);
        f.kmh=f.mph;
        int label=0;
        for(auto box:marks[i%3]) if(box.r) {
            paint(f.kmh,box,std::to_string(label),bottomUp);
            label+=40;
        }
        paint(f.kmh,{36,101,68,112},"KM/H",bottomUp);
        seen=f.ready=true;
        apply(f.kmh);
        return true;
    }
    return false;
}
}

X86_EXTERN_FUNC(__imp__sub_000DA500);
X86_FUNC(sub_000DA500) {
    const uint32_t obj=ctx.ecx;
    if(!mc3_dial::update(base,obj)){
        __imp__sub_000DA500(ctx,base);
        return;
    }
    const float original=X86_MEMF32(obj+0x3c);
    const float adjusted=original*1.00584f;
    if(std::isfinite(adjusted)) X86_MEMF32(obj+0x3c)=adjusted;
    __imp__sub_000DA500(ctx,base);
    if(mc3_dial::valid(obj,64) && X86_MEMF32(obj+0x3c)==adjusted)
        X86_MEMF32(obj+0x3c)=original;
}
