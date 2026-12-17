#include "kernel/memory.h"
#include <cstring>

namespace {
struct WheelScope {
    uint32_t scratch=0, depth=0, parts=0, meshes=0;
    uint32_t objects[8][3]{};
};
thread_local WheelScope wheels;
}
X86_EXTERN_FUNC(__imp__sub_00106F90);
X86_FUNC(sub_00106F90){
    auto& w=wheels;
    auto obj=ctx.ecx;
    if(mc3::wheel && obj && w.depth<8){
        auto n=X86_MEM32(obj+0x3808);
        auto slot=ctx.esp+12;
        auto src=X86_MEM32(slot);
        if(n>=1 && n<=8 && src && src<=UINT32_MAX-16*n &&
           mem::IsCommitted(src) && mem::IsCommitted(src+16*n-1)){
            if(!w.scratch)w.scratch=mem::AllocSystem(128*8,16);
            if(w.scratch){
                auto tmp=w.scratch+128*w.depth;
                auto& parts=w.objects[w.depth++];
                parts[0]=X86_MEM32(obj+0xcc);
                parts[1]=X86_MEM32(obj+0xc4);
                parts[2]=X86_MEM32(obj+0xd0);
                std::memcpy(base+tmp,base+src,n*16);
                for(unsigned i=0;i<n;++i)X86_MEM32(tmp+i*16+12)=0;
                X86_MEM32(slot)=tmp;
                __imp__sub_00106F90(ctx,base);
                X86_MEM32(slot)=src;
                --w.depth;
                return;
            }
        }
    }
    __imp__sub_00106F90(ctx,base);
}
X86_EXTERN_FUNC(__imp__sub_001B5F20);
X86_FUNC(sub_001B5F20){
    auto& w=wheels;
    if(w.depth && w.parts<8 && ctx.ecx){
        for(auto part:w.objects[w.depth-1]){
            if(part!=ctx.ecx)continue;
            auto slot=ctx.esp+16;
            auto saved=X86_MEM32(slot);
            ++w.parts;
            X86_MEM32(slot)=0;
            __imp__sub_001B5F20(ctx,base);
            X86_MEM32(slot)=saved;
            --w.parts;
            return;
        }
    }
    __imp__sub_001B5F20(ctx,base);
}
X86_EXTERN_FUNC(__imp__sub_001B8470);
X86_FUNC(sub_001B8470){
    auto& w=wheels;
    if(w.parts && w.meshes<8 && ctx.ecx && X86_MEM32(ctx.ecx+0x1c)){
        auto slot=ctx.ecx+0x18;
        auto saved=X86_MEM8(slot);
        ++w.meshes;
        X86_MEM8(slot)=0;
        __imp__sub_001B8470(ctx,base);
        X86_MEM8(slot)=saved;
        --w.meshes;
    }else __imp__sub_001B8470(ctx,base);
}
