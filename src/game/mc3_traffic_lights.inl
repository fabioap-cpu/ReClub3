// Traffic models have two glow_headlight locators, but no owned projector.
// Collect the visible cars during their native lamp pass. Keep only opaque IDs for ranking across draws
// and never dereference a stale vehicle address or change the race vehicles' linked list nodes.
#include <cmath>
#include <cstring>
#include "kernel/memory.h"

namespace traffic_lamps {
constexpr unsigned limit=4, stride=0x160;
struct Lamp { uint32_t key; float d2, rank, matrix[12]; };
struct Frame {
    Lamp lamps[limit];
    unsigned count=0;
    uint32_t previous[limit]{};
    float gain[limit]{};
    unsigned queued=0;
    uint32_t storage=0,world=0;
};
static thread_local Frame frame;
static void collect(uint8_t* base,uint32_t camera,uint32_t car,uint32_t mounts){
    const auto world=X86_MEM32(0x557ed0);
    if(!world || X86_MEM32(world+4)!=2 || !camera || !car || !mounts)return;
    auto& f=frame;
    if(f.world!=world){f.count=0;f.world=world;std::memset(f.previous,0,sizeof(f.previous));}
    Lamp l{};
    l.key=car;
    std::memcpy(l.matrix,base+car,48);
    for(int j=0;j<3;j++){
        const float delta=l.matrix[9+j]-X86_MEMF32(camera+0xdc+j*4);
        l.d2+=delta*delta;
    }
    if(!(l.d2<50.f*50.f))return;
    // Use the midpoint between the model's actual lamp sockets.
    for(int axis=0;axis<3;axis++){
        float local=.5f*(X86_MEMF32(mounts+36+axis*4)+X86_MEMF32(mounts+84+axis*4));
        if(!(std::abs(local)<15.f))return;
        for(int j=0;j<3;j++)l.matrix[9+j]+=local*l.matrix[axis*3+j];
    }
    // Retain a selected vehicle until a challenger is appreciably closer.
    l.rank=l.d2;
    for(auto id:f.previous)if(id==car){l.rank*=.81f;break;}
    unsigned far=0;
    for(unsigned i=0;i<f.count;++i){
        if(f.lamps[i].key==car){f.lamps[i]=l;return;}
        if(f.lamps[i].rank>f.lamps[far].rank)far=i;
    }
    if(f.count<limit)f.lamps[f.count++]=l;
    else if(l.rank<f.lamps[far].rank)f.lamps[far]=l;
}
}
X86_EXTERN_FUNC(__imp__sub_00097470);
X86_FUNC(sub_00097470){
    if(mc3::style && X86_MEM32(ctx.esp)==0x74413 && X86_MEM32(ctx.esp+12)==2)
        traffic_lamps::collect(base,ctx.ecx,X86_MEM32(ctx.esp+4),X86_MEM32(ctx.esp+8));
    __imp__sub_00097470(ctx,base);
}
// Nearby traffic can also submit its lamps through the second glow pass.
// Both paths use the same car matrix, so collect() merges repeat submissions.
X86_EXTERN_FUNC(__imp__sub_00097CE0);
X86_FUNC(sub_00097CE0){
    if(mc3::style && X86_MEM32(ctx.esp)==0x758d1 && X86_MEM32(ctx.esp+12)==2)
        traffic_lamps::collect(base,ctx.ecx,X86_MEM32(ctx.esp+8),X86_MEM32(ctx.esp+16));
    __imp__sub_00097CE0(ctx,base);
}
X86_EXTERN_FUNC(__imp__sub_0003C430);
X86_EXTERN_FUNC(__imp__sub_0003D920);
namespace traffic_lamps {
static void submit(X86Context ctx,uint8_t* base){
    auto& f=frame;
    unsigned count=f.count;
    f.count=0;
    f.queued=0;
    std::memset(f.previous,0,sizeof(f.previous));
    auto race=X86_MEM32(0x53f2e0);
    if(!count || !race || X86_MEM32(race+0x50)!=1 || f.world!=X86_MEM32(0x557ed0) ||
       X86_MEM32(f.world+4)!=2 || X86_MEM32(0x53f2d4)==5)return;
    // Borrow only a currently queued car's projection settings and textures.
    // 3D920 consumes all nodes synchronously and clears the head on return.
    auto source=X86_MEM32(0x4ea730);
    if(!source || !X86_MEM32(source) || X86_MEM32(source+0x40)!=X86_MEM32(0x4ea754))return;
    if(!f.storage)f.storage=mem::AllocSystem(limit*stride,16);
    if(!f.storage)return;
    for(unsigned i=0;i<count;i++){
        f.previous[i]=f.lamps[i].key;
        // Smooth the outer ten metres instead of cutting a full beam at 50 m.
        float t=std::clamp((50.f-std::sqrt(f.lamps[i].d2))*.1f,0.f,1.f);
        f.gain[i]=t*t*(3.f-2.f*t);
        ++f.queued;
        const auto node=f.storage+i*stride,mat=node+0x130;
        std::memcpy(base+node,base+source,0x128);
        std::memcpy(base+mat,f.lamps[i].matrix,48);
        ctx.ecx=node;
        X86_PUSH32(0);
        X86_PUSH32(mat);
        X86_PUSH32(0);
        __imp__sub_0003C430(ctx,base);
    }
}
}
X86_FUNC(sub_0003D920){
    if (mc3::style) traffic_lamps::submit(ctx,base);
    else traffic_lamps::frame.count=0;
    __imp__sub_0003D920(ctx,base);
    traffic_lamps::frame.queued=0;
}

// 3D3FB reads the last racing car's xenon flag for the entire queue. Keep
// civilian lamps on their regular palette and restore racing state immediately.
X86_EXTERN_FUNC(__imp__sub_0003C610);
X86_FUNC(sub_0003C610){
    const auto& f=traffic_lamps::frame;
    const auto offset=ctx.ecx-f.storage;
    if(!f.queued || offset>=f.queued*traffic_lamps::stride ||
       offset%traffic_lamps::stride || X86_MEM32(ctx.esp)!=0x3d9b7){
        __imp__sub_0003C610(ctx,base);
        return;
    }
    const float gain=f.gain[offset/traffic_lamps::stride];
    const auto xenon=X86_MEM8(0x4ea760);
    X86_MEM8(0x4ea760)=0;
    uint32_t saved[3];
    for(unsigned i=0;i<3;i++){
        const auto addr=0x4ad9dc+i*4;
        saved[i]=X86_MEM32(addr);
        X86_MEMF32(addr)*=gain;
    }
    __imp__sub_0003C610(ctx,base);
    for(unsigned i=0;i<3;i++)X86_MEM32(0x4ad9dc+i*4)=saved[i];
    X86_MEM8(0x4ea760)=xenon;
}
