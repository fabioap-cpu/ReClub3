#include "app/mc3.h"
#include "xdk/hle.h"
#include "cpu/x86_ops.h"
#include <chrono>
#include <algorithm>
#include <bit>

// The game calls one of four world updates before its separate draw routine.
// Account for wall time here, never by editing the guest's time scale.
namespace {
using Clock=std::chrono::steady_clock;
int due(uint8_t* base,uint32_t fn) {
    struct State { Clock::time_point last{}; double remainder=0; uint32_t fn=0,mode=0,step=0; };
    static thread_local State s;
    if(!fn){
        s={};
        mc3::pressed.exchange(false);
        return 0;
    }
    auto now=Clock::now();
    uint32_t world=X86_MEM32(0x557ed0);
    uint32_t mode=world?X86_MEM32(world+4):0;
    uint32_t bits=X86_MEM32(0x4b2d58);
    bool fixed=X86_MEM32(0x534770)==1 && (bits==0x3d088889 || bits==0x3c888889);
    double elapsed=std::chrono::duration<double>(now-s.last).count();
    const bool inputEdge=mc3::pressed.exchange(false);
    if(!fixed || !world || X86_MEM8(world+9) || X86_MEM8(world+10) ||
       X86_MEM8(0x559700) || !X86_MEM32(0x534768) || elapsed>1.0 ||
       fn!=s.fn || mode!=s.mode || bits!=s.step){
        s={now,0,fn,mode,bits};
        return 1;
    }
    s.last=now;
    double step=std::bit_cast<float>(bits);
    s.remainder=s.remainder+std::min(elapsed,.1);
    int n=int(s.remainder/step+1e-6);
    n=std::max(n,0);
    // Consume a button edge now and debit the next fixed step.
    if(!n && inputEdge && s.remainder>=0)n=1;
    s.remainder-=n*step;
    if(s.remainder<0 && s.remainder>-1e-7)s.remainder=0;
    return n;
}
}
// The guest stores a step as an integer number of 1/65535 seconds.
 // Preserve sub-unit residue for live variable updates only.
static thread_local bool inDrive=false;
static thread_local unsigned blurPercent=100;
X86_EXTERN_FUNC(__imp__sub_002DAE60);
X86_FUNC(sub_002DAE60){
    if(inDrive && X86_MEM32(ctx.esp)==0x20b808){
        static thread_local double residue=0;
        const double units=X87_ST(0);
        if(units>0 && units<65535){
            const double adjusted=units+residue;
            X87_ST(0)=adjusted;
            residue=adjusted-double(uint32_t(adjusted));
        }else residue=0;
    }
    const bool layer=blurPercent<100 && X86_MEM32(ctx.esp)==0x43bb9;
    __imp__sub_002DAE60(ctx,base);
    if(layer){
        const unsigned alpha=ctx.eax&255u;
        ctx.eax=(ctx.eax&~255u)|((alpha*blurPercent+50u)/100u);
    }
}
static bool drive(X86Context& ctx,uint8_t* base,void (*run)(X86Context&,uint8_t*)){
    auto world=X86_MEM32(0x557ed0);
    if(!mc3::variable || !mc3::unlock || !X86_MEM32(0x53f2e0) || X86_MEM32(0x534770)!=1 || !world || X86_MEM32(world+4)!=2 ||
       X86_MEM32(0x4b2d58)!=0x3d088889 || X86_MEM8(world+9) ||
       X86_MEM8(world+10) || X86_MEM8(0x559700) ||
       (X86_MEM32(0x534ac4) && X86_MEM8(0x534a9c)))return false;
    // Enable the engine's own variable-time path only in live driving.
    auto round=X86_MEM8(0x534776);
    auto freq=X86_MEM32(0x4b2d54);
    X86_MEM32(0x534770)=0;
    X86_MEM32(0x4b2d58)=0;
    X86_MEMF32(0x4b2d54)=60.f;
    X86_MEM8(0x534776)=0;
    auto oldLimit=X86_MEM32(0x4b2d5c);
    const auto minimum=X86_MEMF32(world+0x50);
    if(minimum>0.f && minimum<10000.f)X86_MEMF32(0x4b2d5c)=1.f/minimum;
    auto applied=X86_MEM32(0x4b2d5c);
    due(base,0);
    inDrive=true;
    run(ctx,base);
    inDrive=false;
    if(X86_MEM32(0x4b2d5c)==applied)X86_MEM32(0x4b2d5c)=oldLimit;
    if(!X86_MEM32(0x534770) && !X86_MEM32(0x4b2d58)){
        X86_MEM32(0x534770)=1;
        X86_MEM32(0x4b2d58)=0x3d088889;
        X86_MEM32(0x4b2d54)=freq;
        X86_MEM8(0x534776)=round;
    }
    return true;
}
#define MC_UPDATE(name,id) \
X86_EXTERN_FUNC(__imp__##name); \
X86_FUNC(name){ \
    if(id==0x1edb0 && drive(ctx,base,__imp__##name))return; \
    int ticks=due(base,id); \
    if(!ticks){ctx.esp+=4;return;} \
    if(ticks==1){__imp__##name(ctx,base);return;} \
    const auto world=X86_MEM32(0x557ed0); \
    const auto mode=world?X86_MEM32(world+4):0; \
    const auto step=X86_MEM32(0x4b2d58); \
    auto original=ctx; \
    uint32_t ret=X86_MEM32(ctx.esp); \
    for(int i=0;i<ticks;++i){ \
        if(i){ctx=original;X86_MEM32(ctx.esp)=ret;} \
        __imp__##name(ctx,base); \
        if(!world || world!=X86_MEM32(0x557ed0) || mode!=X86_MEM32(world+4) || \
           step!=X86_MEM32(0x4b2d58) || X86_MEM8(world+9) || X86_MEM8(world+10) || \
           X86_MEM8(0x559700)||!X86_MEM32(0x534768))break; \
    } \
}
MC_UPDATE(sub_0001EBF0,0x1ebf0)
MC_UPDATE(sub_0001EDB0,0x1edb0)
MC_UPDATE(sub_0001F1D0,0x1f1d0)
MC_UPDATE(sub_0001F400,0x1f400)

#include "mc3_lights.inl"
#include "mc3_distance.inl"

// The strip builder consumes new samples before setting its projection.
// Adjust the three half-width components only for the duration of this draw.
// This also collapses the strip at zero for additive shader variants.
namespace {
struct TrailWidth {
    uint32_t samples=0,count=0;
    uint32_t saved[64][3];
};
thread_local TrailWidth* drawingTrail=nullptr;
}
X86_EXTERN_FUNC(__imp__sub_002D5380);
X86_FUNC(sub_002D5380){
    auto* t=drawingTrail;
    if(t && X86_MEM32(ctx.esp)==0x31b6d && !t->count){
        auto count=X86_MEM32(ctx.edi+0x34);
        auto samples=X86_MEM32(ctx.edi+0x30);
        if(samples && count>=2 && count<=64){
            t->samples=samples;
            t->count=count;
            const float width=std::min(mc3::StreakLevel(),100u)*.01f;
            for(unsigned i=0;i<count;++i)
                for(unsigned j=0;j<3;++j){
                    auto a=samples+44*i+28+4*j;
                    t->saved[i][j]=X86_MEM32(a);
                    X86_MEMF32(a)=width==0.f?0.f:X86_MEMF32(a)*width;
                }
        }
    }
    __imp__sub_002D5380(ctx,base);
}
// Keep the newest light sample current on every draw, but age the
// history at the title's 30 Hz cadence. No synthesized poses or frames.
X86_EXTERN_FUNC(__imp__sub_00031B00);
X86_FUNC(sub_00031B00){
    auto obj=ctx.ecx;
    auto index=X86_MEM32(obj+0x38);
    auto count=X86_MEM32(obj+0x34);
    auto samples=X86_MEM32(obj+0x30);
    uint32_t clock=X86_MEM32(0x4cb6c8);
    struct History {uint32_t object=0,buf=0,clock=0;};
    static thread_local History history[128];
    auto& h=history[(obj/0x21c)%128];
    bool hold=h.object==obj && h.buf==samples && h.clock==clock && mc3::unlock;

    // Keep the title's current light sample even when the trail is off.
    // 32220 controls the trail opacity independently of history updates.
    const auto pending=X86_MEM32(obj+0x218);
    TrailWidth t;
    auto previous=drawingTrail;
    drawingTrail=mc3::StreakLevel()<100?&t:nullptr;
    __imp__sub_00031B00(ctx,base);
    drawingTrail=previous;
    if(t.count && X86_MEM32(obj+0x30)==t.samples)
        for(unsigned i=0;i<t.count;++i)
            std::memcpy(base+t.samples+44*i+28,t.saved[i],12);
    if(pending && X86_MEM32(obj+0x38)!=index && !hold)
        h={obj,samples,clock};
    mc3_lights::sample(base,obj,pending,clock);
    if(hold && pending==1 && count>=2 && count<=64 && index<count &&
        X86_MEM32(obj+0x30)==samples && X86_MEM32(obj+0x38)==(index+1)%count)
        X86_MEM32(obj+0x38)=index;
}
// The streak pass looks up 256 intensities. Keep title-side changes to the table.
X86_EXTERN_FUNC(__imp__sub_00032220);
X86_FUNC(sub_00032220){
    if(mc3::StreakLevel()==100){__imp__sub_00032220(ctx,base);return;}
    uint32_t saved[256],scaled[256];
    const float gain=std::min(mc3::StreakLevel(),100u)*.01f;
    for(unsigned i=0;i<256;i++){
        saved[i]=X86_MEM32(0x4d5ef8+i*4);
        scaled[i]=std::bit_cast<uint32_t>(std::clamp(std::bit_cast<float>(saved[i])*gain,0.f,1.f));
        X86_MEM32(0x4d5ef8+i*4)=scaled[i];
    }
    __imp__sub_00032220(ctx,base);
    for(unsigned i=0;i<256;i++)
        if(X86_MEM32(0x4d5ef8+i*4)==scaled[i])X86_MEM32(0x4d5ef8+i*4)=saved[i];
}
// The recompiler folds 43540 into its tail-call entry at 44230.
X86_EXTERN_FUNC(__imp__sub_00044230);
X86_FUNC(sub_00044230){
    // Full-strength Original uses the title's own zoom layers and thresholds.
    if (!mc3::style && mc3::BlurLevel()==100) {
        __imp__sub_00044230(ctx,base);
        return;
    }
    const auto fade=ctx.ecx+0x278;
    const auto old=X86_MEM32(fade);
    const auto previous=blurPercent;
    const auto radius=ctx.ecx+0x274;
    const auto oldRadius=X86_MEM32(radius);
    blurPercent=std::min(mc3::BlurLevel(),100u);
    // 43574 starts a full scene copy at 0.001, but 43B9B rejects
    // every layer until the strongest one exceeds 0.01. Avoid replacing
    // the sharp scene with a filtered copy when no layer can contribute.
    if(X86_MEM32(ctx.esp)==0x463c1){
        // The Remaster integrates camera and independent rigid-body motion
        // before UI. Only retire the full-scene zoom layers on that path.
        if (mc3::nativeExposure.load(std::memory_order_relaxed)) blurPercent=0;
        const auto world=X86_MEM32(0x557ed0);
        const float peak=2.f*X86_MEMF32(fade)*X86_MEMF32(ctx.esp+4);
        if((world && X86_MEM8(world+9)) || !X86_MEM32(ctx.ecx+0x270) ||
           !(peak>0.01f) || peak*255.f*blurPercent<50.f)
            blurPercent=0;
        else if(blurPercent && X86_MEM8(ctx.ecx+0x24d)){
            // At low weights the downsampled background survives the composite
            // instead of the full-size image. Keep the native taps above that
            // range and transfer the remaining attenuation to their spacing.
            const float weight=peak*(blurPercent*.01f);
            constexpr float floorWeight=16.f/255.f;
            if(weight<floorWeight){
                X86_MEMF32(radius)*=weight/floorWeight;
                X86_MEMF32(fade)*=floorWeight/peak;
                blurPercent=100;
            }
        }
    }
    // Use the original early return, including guest stack cleanup.
    if(!blurPercent)X86_MEM32(fade)=0;
    const auto applied=X86_MEM32(fade),spacing=X86_MEM32(radius);
    __imp__sub_00044230(ctx,base);
    if(X86_MEM32(fade)==applied)X86_MEM32(fade)=old;
    if(X86_MEM32(radius)==spacing)X86_MEM32(radius)=oldRadius;
    blurPercent=previous;
}

#include "../common/mc3_options.inl"

// 1F510 increments this transition clock every draw, independently of
// the four world updates. Advance by 30 Hz wall time instead.
X86_EXTERN_FUNC(__imp__sub_0001F510);
X86_FUNC(sub_0001F510){
    static thread_local auto previous=Clock::now();
    static thread_local double phase=0;
    auto now=Clock::now();
    double dt=std::chrono::duration<double>(now-previous).count();
    previous=now;
    if(!mc3::active || dt>1.0){
        phase=0;
        __imp__sub_0001F510(ctx,base);
        return;
    }
    dt=std::min(dt,.1);
    phase+=dt*30.0;
    uint32_t whole=uint32_t(phase+1e-6);
    phase=std::max(0.,phase-whole);
    uint32_t clock=X86_MEM32(0x4cb6c8)+whole;
    if(mc3::paused){
        X86_MEM32(0x4cb6c8)=clock;
        __imp__sub_0001F510(ctx,base);
        X86_MEM32(0x4cb6c8)=clock;
        return;
    }
    // Scope the render delta to the draw call. Physics still owns the
    // fixed step and the original time scale, including replay slowdowns.
    uint32_t world=X86_MEM32(0x557ed0);
    uint32_t scene=X86_MEM32(0x557eec);
    uint32_t game=X86_MEM32(0x53f2e0);
    uint32_t oldA=X86_MEM32(0x4b2d48), oldB=X86_MEM32(0x4b2d4c), oldRaw=X86_MEM32(0x4b2d70);
    uint32_t oldScene=scene?X86_MEM32(scene+0x10):0;
    float scale=std::bit_cast<float>(uint32_t(X86_MEM32(0x4b2d6c)));
    float scaled=float(dt)*scale;
    float visual=game && X86_MEM8(game+0x108)?float(dt):scaled;
    if(world && X86_MEM8(world+9))visual=0;
    auto visualBits=std::bit_cast<uint32_t>(visual);
    if(scene)X86_MEM32(scene+0x10)=visualBits;
    X86_MEM32(0x4b2d48)=X86_MEM32(0x4b2d4c)=std::bit_cast<uint32_t>(scaled);
    X86_MEM32(0x4b2d70)=std::bit_cast<uint32_t>(float(dt));
    X86_MEM32(0x4cb6c8)=clock;
    __imp__sub_0001F510(ctx,base);
    X86_MEM32(0x4cb6c8)=clock;
    if(world==X86_MEM32(0x557ed0)){
        X86_MEM32(0x4b2d48)=oldA;
        X86_MEM32(0x4b2d4c)=oldB;
        X86_MEM32(0x4b2d70)=oldRaw;
    }
    if(scene && scene==X86_MEM32(0x557eec) && X86_MEM32(scene+0x10)==visualBits)
        X86_MEM32(scene+0x10)=oldScene;
}

#include "mc3_pause.inl"
#include "mc3_env.inl"
static uint32_t envObj=0;
X86_EXTERN_FUNC(__imp__sub_00332BD0);
X86_FUNC(sub_00332BD0){
    uint32_t obj=ctx.ecx;
    __imp__sub_00332BD0(ctx,base);
    mc3::PublishEnv(base,obj);
}
static void reflect(uint8_t* base,uint32_t obj){
    if(obj && X86_MEM32(obj)==0x4a1f4c){
        if(envObj!=obj || !mc3::envColor.load())mc3::PublishEnv(base,obj);
        envObj=obj;
        X86_MEM8(obj+12)=mc3::reflection==2?0:1;
    }
}
X86_EXTERN_FUNC(__imp__sub_00332A60);
X86_FUNC(sub_00332A60){
    auto obj=ctx.ecx;
    __imp__sub_00332A60(ctx,base);
    reflect(base,obj);
}

X86_EXTERN_FUNC(__imp__sub_003334C0);
X86_FUNC(sub_003334C0){
    if(ctx.ecx==envObj){envObj=0;mc3::PublishEnv(base,0);}
    __imp__sub_003334C0(ctx,base);
}
// 1F9D0 contains its own loop. Only the clock read at 1FA04 is
// the start of a new iteration, including frames with zero world ticks.
X86_EXTERN_FUNC(__imp__sub_0020E150);
X86_FUNC(sub_0020E150){
    if(X86_MEM32(ctx.esp)==0x1fa09){
        mc3::reflectionLevel.store(std::min(mc3::reflection,2u),std::memory_order_relaxed);
        if(envObj)reflect(base,envObj);
        auto world=X86_MEM32(0x557ed0);
        auto mode=world?X86_MEM32(world+4):0;
        if(mode>=5 && mode<=7 && X86_MEM32(0x53f2e0) && !X86_MEM8(world+10) &&
            X86_MEM32(0x534770)==1 && X86_MEM32(0x4b2d58)==0x3c888889 &&
            (!X86_MEM32(0x534ac4) || !X86_MEM8(0x534a9c)))
            X86_MEM32(0x4b2d58)=0x3d088889;
    }
    __imp__sub_0020E150(ctx,base);
}

// Optional driving changes. All default to the unmodified guest paths.
X86_EXTERN_FUNC(__imp__sub_00124FF0);
X86_FUNC(sub_00124FF0){
    if(mc3::noArcade){ctx.esp+=4;return;}
    __imp__sub_00124FF0(ctx,base);
}
X86_EXTERN_FUNC(__imp__sub_0012EF80);
X86_FUNC(sub_0012EF80){
    if(mc3::noArcade){ctx.esp+=4;return;}
    __imp__sub_0012EF80(ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_000EF6E0);
X86_FUNC(sub_000EF6E0){
    if(mc3::noDamage){
        ctx.eax=X86_MEM32(ctx.esp+4);
        ctx.esp+=20;
        return;
    }
    __imp__sub_000EF6E0(ctx,base);
}
X86_EXTERN_FUNC(__imp__sub_000F2900);
X86_FUNC(sub_000F2900){
    if(mc3::noDamage){ctx.esp+=4;return;}
    __imp__sub_000F2900(ctx,base);
}

#include "mc3_camera.inl"
#include "mc3_wheels.inl"


#include "mc3_fire.inl"
#include "mc3_ai.inl"


// The pedestrian manager consumes a fixed 1/30 s update. The world
// supplies real elapsed seconds on the stack, even at high render rates.
X86_EXTERN_FUNC(__imp__sub_002224A0);
X86_FUNC(sub_002224A0){
    static thread_local uint32_t manager=0;
    static thread_local double phase=0;
    const auto sp=ctx.esp;
    if(!inDrive || X86_MEM32(sp)!=0x1edab){
        manager=0;phase=0;
        __imp__sub_002224A0(ctx,base);
        return;
    }
    const auto dt=X86_MEMF32(sp+4);
    if(manager!=ctx.ecx){manager=ctx.ecx;phase=0;}
    constexpr double step=1./30.;
    if(dt>=0 && dt<=1.f)phase+=dt;
    const unsigned elapsed=unsigned(phase/step+1e-5);
    phase=std::max(0.,phase-elapsed*step);
    if(!elapsed){ctx.eax=0;ctx.esp+=8;return;}
    const auto original=ctx;
    const uint32_t arg=X86_MEM32(sp+4);
    for(unsigned i=0;i<std::min(3u,elapsed);i++){
        if(i)ctx=original;
        X86_MEM32(sp)=0x1edab;
        X86_MEMF32(sp+4)=float(step);
        __imp__sub_002224A0(ctx,base);
    }
    X86_MEM32(sp)=0x1edab;
    X86_MEM32(sp+4)=arg;
}

// Only the player's main projection. Leave mirrors, shadows, UI and
// off-screen cameras at their own near and far planes.
X86_EXTERN_FUNC(__imp__sub_002D4AE0);
X86_FUNC(sub_002D4AE0){
    const auto sp=ctx.esp;
    const auto world=X86_MEM32(0x557ed0);
    if(mc3::distance!=100 && world && X86_MEM32(world+4)==2 && (X86_MEM32(sp)==0x1387be || X86_MEM32(sp)==0x13879f || X86_MEM32(sp)==0x138e6c)){
        const float nearZ=X86_MEMF32(sp+12),farZ=X86_MEMF32(sp+16);
        if(nearZ>0 && nearZ<10 && farZ>50 && farZ<50000){
            X86_MEMF32(sp+16)=farZ*(std::clamp(mc3::distance,50u,200u)/100.f);
            __imp__sub_002D4AE0(ctx,base);
            X86_MEMF32(sp+16)=farZ;
            return;
        }
    }
    __imp__sub_002D4AE0(ctx,base);
}

#include "mc3_police.inl"

#include "mc3_headlights.inl"

#include "mc3_traffic_lights.inl"

// The call at 0x7561A is the drop_shadow part of aiAmbientVehicle::Render.
// Keep AGE's terrain sampling and part selection intact for the next frame,
// including an immediate return to Original. Only skip the flat shadow mesh.
X86_EXTERN_FUNC(__imp__sub_001B5DC0);
X86_FUNC(sub_001B5DC0) {
    if (X86_MEM32(ctx.esp)==0x0007561D &&
        mc3::nativeExposure.load(std::memory_order_relaxed)) {
        mc3::retiredTrafficShadows.fetch_add(1,std::memory_order_relaxed);
        ctx.esp+=28;  // tail call to 0xE9360, both exits return with ret 0x18
        return;
    }
    __imp__sub_001B5DC0(ctx,base);
}
