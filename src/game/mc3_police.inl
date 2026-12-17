// Cruise event setup (reference RVA 130710). Guest objects stay on the
// game's heap and are consumed by the ordinary event teardown.
#include "kernel/memory.h"
#include <cmath>
#include <cstring>

X86_EXTERN_FUNC(__imp__sub_001E43C0);
X86_EXTERN_FUNC(__imp__sub_001B3C60);
X86_EXTERN_FUNC(__imp__sub_001B3CD0);
X86_EXTERN_FUNC(__imp__sub_001CA210);
X86_EXTERN_FUNC(__imp__sub_001D2130);
X86_EXTERN_FUNC(__imp__sub_00271D20);
X86_EXTERN_FUNC(__imp__sub_00272F70);
X86_EXTERN_FUNC(__imp__sub_001E6BC0);

namespace mc3_police {
struct Pose { float x,y,z,dx,dz; };
struct City { const char *name, *model; Pose patrol[2]; };
static constexpr City cities[] = {
    {"sd","vp_impalass_cop_s_96", {
        {169.672f,0.15f,70.681f,-0.620054f,-0.784559f},
        {822.322f,0.f,260.597f,-0.998308f,0.058144f}}},
    {"atlanta","vp_impalass_cop_a_96", {
        {-380.433f,7.15f,547.42f,-0.799394f,-0.600807f},
        {469.326416f,0.15332f,-557.9730835f,-0.843662f,0.536875f}}},
    {"detroit","vp_impalass_cop_d_96", {
        {132.1643219f,0.000015f,-105.47644f,1.f,-0.000002f},
        {-750.672f,-7.15f,193.133f,0.f,1.f}}}
};

static bool valid(uint32_t p, uint32_t size){
    return p>=0x10000 && p<=UINT32_MAX-(size-1) &&
           mem::IsCommitted(p) && mem::IsCommitted(p+size-1);
}

static uint32_t guest(X86Context ctx, uint8_t* base, X86Func* fn,
                      uint32_t object, uint32_t arg=UINT32_MAX){
    ctx.ecx=object;
    if(arg!=UINT32_MAX) X86_PUSH32(arg);
    X86_PUSH32(0);
    fn(ctx,base);
    return ctx.eax;
}

static int findModel(uint8_t* base, const char* model){
    const uint32_t pool=X86_MEM32(0x557eb0), n=X86_MEM16(0x557eb4);
    if(!n || n>1024 || pool<0x10000 || pool>UINT32_MAX-n*40) return -1;
    for(uint32_t i=0;i<n;++i){
        const uint32_t row=pool+i*40;
        if(!valid(row,12)) return -1;
        const uint32_t p=X86_MEM32(row);
        if(!valid(p,21) || X86_MEM8(p+20)) continue;
        unsigned j=0;
        for(;j<20;++j){
            int c=X86_MEM8(p+j);
            if(c>='A' && c<='Z') c+='a'-'A';
            if(c!=model[j]) break;
        }
        if(j==20){
            const uint32_t type=X86_MEM32(row+8);
            return type==9 || type==10 ? int(i) : -1;
        }
    }
    return -1;
}

static uint32_t prepare(X86Context& ctx,uint8_t* base){
    const uint32_t race=X86_MEM32(0x53f2e0);
    if(!valid(race,0x10e) || X86_MEM8(race+0x108) || !X86_MEM8(race+0x10d) ||
       X86_MEM32(race+0x18)!=1 || X86_MEM8(race+0x48) ||
       !valid(ctx.ecx,12) || X86_MEM32(ctx.ecx+8)) return 0;
    const uint32_t mgr=X86_MEM32(0x533e24);
    if(!valid(mgr,8)) return 0;
    const uint32_t event=X86_MEM32(mgr+4);
    if(!valid(event,0x65c) || X86_MEM32(event)!=0x46a7d8 ||
       X86_MEM32(event+0x10)!=1 || X86_MEM32(event+0x1c)) return 0;
    const uint32_t pos=X86_MEM32(event+0x18), index=X86_MEM32(race);
    const uint32_t table=X86_MEM32(0x557ee4);
    if(pos>=4 || index>=3 || !valid(table,index*0x50+4)) return 0;
    const uint32_t name=X86_MEM32(table+index*0x50);
    const City* city=nullptr;
    for(const auto& c:cities){
        const auto len=std::strlen(c.name)+1;
        if(valid(name,uint32_t(len)) && !std::memcmp(base+name,c.name,len)) city=&c;
    }
    if(!city) return 0;
    const int model=findModel(base,city->model);
    if(model<0) return 0;

    constexpr uint32_t a=0x88,b=0x60;
    const uint32_t oldA=X86_MEM32(event+0x2c), oldB=X86_MEM32(event+0x658);
    if((oldA && !valid(oldA-4,4)) || (oldB && !valid(oldB-4,4))) return 0;
    const uint32_t count=oldA?X86_MEM32(oldA-4):0;
    if(count>=4 || count<pos || count!=(oldB?X86_MEM32(oldB-4):0) ||
       (count && (!valid(oldA,count*a) || !valid(oldB,count*b)))) return 0;

    // Reserve everything before changing either parallel array.
    const uint32_t sizes[]={4+(count+2)*a,4+(count+2)*b,0x108,0x30,0x108,0x30};
    uint32_t blocks[6]={};
    for(unsigned i=0;i<6;++i){
        blocks[i]=guest(ctx,base,__imp__sub_001B3C60,0,sizes[i]);
        if(!valid(blocks[i],sizes[i])){
            while(i) guest(ctx,base,__imp__sub_001B3CD0,0,blocks[--i]);
            return 0;
        }
    }
    for(unsigned i=0;i<2;++i){
        std::memset(base+blocks[i],0,sizes[i]);
        X86_MEM32(blocks[i])=count+2;
    }
    const uint32_t newA=blocks[0]+4,newB=blocks[1]+4;
    for(uint32_t i=0;i<count+2;++i){
        guest(ctx,base,__imp__sub_001CA210,newA+a*i);
        guest(ctx,base,__imp__sub_001D2130,newB+b*i);
    }
    for(unsigned j=0;j<2;++j){
        const uint32_t r=newA+a*(pos+j), car=blocks[2+j*2], extra=blocks[3+j*2];
        guest(ctx,base,__imp__sub_00271D20,car);
        X86_MEM32(r+0x64)=car;
        guest(ctx,base,__imp__sub_00272F70,car,model);
        guest(ctx,base,__imp__sub_001E6BC0,extra,0);
        X86_MEM32(r+0x48)=extra;
        X86_MEM32(r)=0x01010102;
        X86_MEM8(r+9)=0;
        const auto& p=city->patrol[j];
        X86_MEMF32(r+0x38)=p.x;
        X86_MEMF32(r+0x3c)=p.y;
        X86_MEMF32(r+0x40)=p.z;
        X86_MEMF32(r+0x44)=std::atan2(-p.dx,-p.dz);
    }
    for(uint32_t i=0;i<count;++i){
        const uint32_t dst=i<pos?i:i+2;
        std::memcpy(base+newA+a*dst,base+oldA+a*i,a);
        std::memcpy(base+newB+b*dst,base+oldB+b*i,b);
    }
    X86_MEM32(event+0x2c)=newA;
    X86_MEM32(event+0x658)=newB;
    if(oldA) guest(ctx,base,__imp__sub_001B3CD0,0,oldA-4);
    if(oldB) guest(ctx,base,__imp__sub_001B3CD0,0,oldB-4);
    return event+0x18;
}
} // namespace mc3_police

X86_FUNC(sub_001E43C0){
    const uint32_t slot=mc3::cruisePolice?mc3_police::prepare(ctx,base):0;
    const uint32_t initial=slot?X86_MEM32(slot):0;
    if(slot) X86_MEM32(slot)=initial+2;
    __imp__sub_001E43C0(ctx,base);
    if(slot) X86_MEM32(slot)=initial;
}
