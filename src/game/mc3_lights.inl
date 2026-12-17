// Included from hooks.cpp. Light resources and their instances must agree
// about the presence of the optional per-light array for their whole life.
#include "kernel/memory.h"

X86_EXTERN_FUNC(__imp__sub_001B3B90);
X86_EXTERN_FUNC(__imp__sub_001B3C00);
X86_EXTERN_FUNC(__imp__sub_0019ED70);
X86_EXTERN_FUNC(__imp__sub_0019EF90);
X86_EXTERN_FUNC(__imp__sub_0019FC00);
X86_EXTERN_FUNC(__imp__sub_0019AA50);
X86_EXTERN_FUNC(__imp__sub_0019AAE0);
X86_EXTERN_FUNC(__imp__sub_0019BAB0);

namespace mc3_lights {
static bool valid(uint32_t addr, uint32_t size){
    return addr >= 0x10000 && addr <= UINT32_MAX-(size-1) &&
           mem::IsCommitted(addr) && mem::IsCommitted(addr+size-1);
}

// The game's heap owns the result. Both heap calls are cdecl. Use a copy
// of the CPU registers so the caller keeps the original return value.
static uint32_t heapCall(X86Context ctx, uint8_t* base, X86Func* fn, uint32_t arg){
    X86_PUSH32(arg);
    X86_PUSH32(0);
    fn(ctx,base);
    return ctx.eax;
}
static bool ensure(X86Context& ctx,uint8_t* base,uint32_t obj,uint32_t n){
    if(n==0 || n>127 || !valid(obj,8))return false;
    if(X86_MEM32(obj+4))return true;
    const auto addr=heapCall(ctx,base,__imp__sub_001B3B90,n*4);
    if(!addr)return false;
    if(!valid(addr,n*4) || !valid(obj,8)){
        heapCall(ctx,base,__imp__sub_001B3C00,addr);
        return false;
    }
    std::memset(base+addr,0,n*4);
    X86_MEM32(obj+4)=addr;
    return true;
}

// The getter at vtable + 0x28 reads the array at container + 4.
// Each offset was checked against the corresponding Xbox getter.
static uint32_t container(uint8_t* base,uint32_t self){
    const auto vt=X86_MEM32(self);
    if(!valid(vt,0x2c) || self>UINT32_MAX-0xcc)return 0;
    switch(X86_MEM32(vt+0x28)){
        case 0x196c40:return self+0x7c;
        case 0x196d70:return self+0xb4;
        case 0x196f00:return self+0xc8;
        case 0x197200:return self+0x14;
        case 0x1972e0:return self+0x2c;
        case 0x197420:return self+0x78;
        case 0x1975a0:return self+0x40;
        case 0x197760:return self+0x8c;
        case 0x1978d0:return self+0x54;
        case 0x197a60:return self+0xa0;
        case 0x197c10:return self+0x68;
        case 0x197f40:return self+0x6c;
        case 0x1980d0:return self+0xb8;
        default:return 0;
    }
}
static void runWithoutSlots(X86Context& ctx,uint8_t* base,X86Func* run,uint32_t resource){
    const uint8_t saved=X86_MEM8(resource+0x98);
    X86_MEM8(resource+0x98)=0;
    run(ctx,base);
    if(valid(resource,0x99))X86_MEM8(resource+0x98)=saved;
}
static void useSlots(X86Context& ctx,uint8_t* base,X86Func* run,bool create){
    if(valid(ctx.ecx,0x14)){
        const auto resource=X86_MEM32(ctx.ecx+0x10);
        if(valid(resource,0x99)){
            const auto obj=container(base,ctx.ecx);
            const bool ready=create ? ensure(ctx,base,obj,X86_MEM8(resource+0x97))
                                    : valid(obj,8) && X86_MEM32(obj+4)!=0;
            if(!ready)return runWithoutSlots(ctx,base,run,resource);
        }
    }
    run(ctx,base);
}
}

X86_FUNC(sub_0019ED70){
    const auto resource=ctx.ecx;
    __imp__sub_0019ED70(ctx,base);
    if(mc3_lights::valid(resource,0x99) &&
       int8_t(X86_MEM8(resource+0x97))>0)X86_MEM8(resource+0x98)=1;
}
X86_FUNC(sub_0019EF90){
    const auto obj=ctx.ecx;
    const auto resource=X86_MEM32(ctx.esp+4);
    if(!mc3_lights::valid(resource,0x99))
        return __imp__sub_0019EF90(ctx,base);
    mc3_lights::runWithoutSlots(ctx,base,__imp__sub_0019EF90,resource);
    if(mc3_lights::valid(resource,0x99) &&
       mc3_lights::ensure(ctx,base,obj,X86_MEM8(resource+0x97)))X86_MEM8(resource+0x98)=1;
}
X86_FUNC(sub_0019FC00){
    const auto obj=ctx.ecx;
    const auto count=X86_MEM8(ctx.esp+8);
    __imp__sub_0019FC00(ctx,base);
    mc3_lights::ensure(ctx,base,obj,count);
}
X86_FUNC(sub_0019AA50){
    mc3_lights::useSlots(ctx,base,__imp__sub_0019AA50,false);
}
X86_FUNC(sub_0019AAE0){
    mc3_lights::useSlots(ctx,base,__imp__sub_0019AAE0,true);
}
X86_FUNC(sub_0019BAB0){
    mc3_lights::useSlots(ctx,base,__imp__sub_0019BAB0,false);
}

// A culled lamp may stop receiving visibility callbacks before it releases
// its strip. Only recycle exhausted strips when the original pool is full.
X86_EXTERN_FUNC(__imp__sub_00031A10);
X86_EXTERN_FUNC(__imp__sub_00031A40);
namespace mc3_lights {
struct Lease { uint32_t obj,owner,array,index,last; };
static thread_local Lease leases[32]{};
static void sample(uint8_t* base,uint32_t obj,uint32_t pending,uint32_t clock){
    if(!pending)return;
    auto offset=obj-X86_MEM32(0x4d62f8)-0x60;
    if(offset<32*0x21c && offset%0x21c==0)leases[offset/0x21c].last=clock;
}
static void reclaim(X86Context ctx,uint8_t* base,uint32_t pool){
    const auto now=X86_MEM32(0x4cb6c8);
    for(unsigned i=0;i<32;++i){
        auto& l=leases[i];
        const auto obj=pool+0x60+i*0x21c;
        if(l.obj!=obj || now-l.last<8 || !X86_MEM8(pool+0x40+i) ||
           X86_MEM32(obj+0x218) || X86_MEM32(obj+0x3c) || !valid(l.owner,0x14))continue;
        auto slot=container(base,l.owner);
        auto resource=X86_MEM32(l.owner+0x10);
        if(!valid(slot,8) || X86_MEM32(slot+4)!=l.array ||
           !valid(resource,0x99) || l.index>=X86_MEM8(resource+0x97))continue;
        auto addr=l.array+4*l.index;
        if(!valid(addr,4) || X86_MEM32(addr)!=obj)continue;
        X86_MEM32(addr)=0;
        X86_MEMF32(obj+0x40)=0.f;
        ctx.ecx=pool;
        X86_PUSH32(obj);
        X86_PUSH32(0);
        __imp__sub_00031A40(ctx,base);
        l={};
        return;
    }
}
}
X86_FUNC(sub_00031A10){
    using namespace mc3_lights;
    const auto pool=ctx.ecx;
    const auto original=ctx;
    __imp__sub_00031A10(ctx,base);
    if(pool!=X86_MEM32(0x4d62f8) || X86_MEM32(original.esp)!=0x19ae63)return;
    if(!ctx.eax){
        reclaim(original,base,pool);
        ctx=original;
        __imp__sub_00031A10(ctx,base);
    }
    if(!ctx.eax)return;
    const auto slot=container(base,original.esi);
    auto& l=leases[(ctx.eax-pool-0x60)/0x21c];
    l={};
    if(valid(slot,8) && original.ebp<127)
        l={ctx.eax,original.esi,X86_MEM32(slot+4),original.ebp,X86_MEM32(0x4cb6c8)};
}
