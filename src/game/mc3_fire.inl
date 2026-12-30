// Restore the damage fire flag inside the vehicle effects update.
// The Xbox routine evaluates the original thresholds and smoke timer.
#include "kernel/memory.h"

X86_EXTERN_FUNC(__imp__sub_00115AB0);
X86_EXTERN_FUNC(__imp__sub_000A5890);
#ifdef MC3_RECONSTRUCTED
X86_EXTERN_FUNC(reconstructed_00276620);
#else
X86_EXTERN_FUNC(__imp__sub_00276620);
#endif

namespace mc3_fire {
struct Update {
    uint32_t owner;
    uint8_t fire;
};
static thread_local Update updates[8];
static thread_local unsigned depth=0;

static bool readable(uint32_t p, uint32_t offset, uint32_t bytes){
    return p>=0x10000 && p<=UINT32_MAX-offset-(bytes-1) &&
           mem::IsCommitted(p+offset) && mem::IsCommitted(p+offset+bytes-1);
}

static bool allowed(uint8_t* base,uint32_t owner){
    if(!readable(owner,0,4))return false;
    const auto car=X86_MEM32(owner);
    if(!readable(car,4,4))return false;
    const auto data=X86_MEM32(car+4);
    if(!readable(data,0x14,4))return false;
    const auto damage=X86_MEM32(data+0x14);
    return readable(damage,0x46,1) && X86_MEM8(damage+0x46)==0;
}
}

X86_FUNC(sub_00115AB0){
    using namespace mc3_fire;
    if(!mc3::engineFire || depth>=8)return __imp__sub_00115AB0(ctx,base);
    updates[depth++]={ctx.ecx,0};
    __imp__sub_00115AB0(ctx,base);
    --depth;
}

X86_FUNC(sub_000A5890){
    using namespace mc3_fire;
    const bool capture=depth && X86_MEM32(ctx.esp)==0x115afe;
    __imp__sub_000A5890(ctx,base);
    if(capture)updates[depth-1].fire=uint8_t((ctx.eax&0xff)==0);
}

X86_FUNC(sub_00276620){
    using namespace mc3_fire;
    if(depth && X86_MEM32(ctx.esp)==0x115ba2){
        const auto& update=updates[depth-1];
        // At entry the return address shifts the caller's [esp+0x30] by 4.
        if(allowed(base,update.owner) && readable(ctx.esp,0x34,1))
            X86_MEM8(ctx.esp+0x34)=update.fire;
    }
#ifdef MC3_RECONSTRUCTED
    reconstructed_00276620(ctx,base);
#else
    __imp__sub_00276620(ctx,base);
#endif
}
