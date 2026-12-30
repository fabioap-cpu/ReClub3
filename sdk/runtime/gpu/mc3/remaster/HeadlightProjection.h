#pragma once

// MC3 Remaster. Observe the assembled draw immediately after UploadConstants.
// One mcSpotlight draws eight nested volumes, followed by its composite.
// Geometry is observed only while the original streams are still bound.
#include "gpu/mc3/remaster/StreetLights.h"
#include "gpu/mc3/remaster/VehicleContacts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace gpu::mc3pc {

// +Z forward. First and last submitted cone layers provide the broad envelope
// and central beam. Slopes are radius / axial distance, before shading falloff.
// One projector belongs to a vehicle. Its origin lies inside the car body.
struct Headlight {
    float position[3], range;
    float direction[3], slopeX;
    float colour[3], slopeY;
    float broadDirection[3], broadRange;
    float broadSlopeX, broadSlopeY, intensity, shadow;
};
static_assert(sizeof(Headlight)==80);

class HeadlightProjection {
public:
    static constexpr uint32_t Capacity=16;
    void Reset() noexcept { size_=step_=0; skipSecond_=false; }
    uint32_t Size() const noexcept { return size_; }
    const Headlight* Data() const noexcept { return lights_.data(); }

    // A projector is centred laterally and starts near the front axle.
    // Avoid claiming a distant or ambiguous source for the player's shadow.
    int Match(const VehicleContact& car) const noexcept {
        int result=-1;
        for (uint32_t j=0; j<size_; ++j) {
            const auto& l=lights_[j];
            float dx[3];
            for (unsigned i=0;i<3;++i) dx[i]=l.position[i]-car.center[i];
            const float front=-Dot(dx,car.rear), height=Dot(dx,car.up);
            if (!(std::abs(Dot(dx,car.right)) < .35f*car.halfWidth &&
                  front > .15f*car.halfLength && front < 1.05f*car.halfLength &&
                  height > .2f && height < 1.75f &&
                  Dot(l.direction,car.rear)<-.9f && Dot(l.broadDirection,car.rear)<-.85f)) continue;
            if (result!=-1) return -1;
            result=int(j);
        }
        return result;
    }

    // Call once for every draw, including off-screen passes and signed blends.
    // k.op is the final PSO operation after the signed fixed-function split.
    // mainScene compares the colour target alone, since the composite has no
    // depth attachment. Return true to suppress only this RGB composite.
    bool Observe(const Assembled& a, const DrawShaders& sh, const PsoKey& k, const DrawConstants& c,
                 uint64_t image, uint32_t prim, uint32_t count, bool sourceIsTarget,
                 bool mainScene, bool replace) noexcept {
        const bool volume=sh.vh==0x841D722231D75196ull && sh.ph==0x8118FD39C52B7DACull;
        if (!volume && !step_) return false;
        if (prim!=6 || a.topology!=Topology::Triangles || !a.strip || !k.has_rt ||
            sh.sprite || sh.prog || k.cull!=1 || k.zwrite ||
            !a.vertex_count || !a.buffer_count || a.buffer_count>a.buffers.size() ||
            (a.index_count ? !a.index_src || a.index_count!=count : a.draw_count!=count))
            return Abort();

        const bool half=c.surf[0]==360 && c.surf[1]==240 && !mainScene;
        const bool full=c.surf[0]==720 && c.surf[1]==480 && mainScene;
        const bool white=image==0x05EEB79DC3F3D6D6ull && c.texsize[0][0]==8 &&
                         c.texsize[0][1]==8 && !sourceIsTarget;

        // Only the eight-layer path actually measured in the captured title.
        // Another quality setting leaves the original RGB draws untouched.
        if (volume) {
            if (step_>=32 || sh.quad || !half || !white || !sh.fixed_transform || a.pretransformed ||
                a.regs!=0x20d || !k.has_ds || !k.zen || k.zfunc!=0x206 ||
                !k.blend || k.src!=1 || k.dst!=1 || k.wmask!=8 ||
                k.op!=((step_&2) ? 0x800Bu : 0x8006u) || count!=((step_&1) ? 76u : 62u))
                return Abort();
            if (!(step_&3)) {
                if (!BeginLayer(c)) return Abort();
            } else {
                if (!SameLayer(c)) return Abort();
                if (step_==1 && !ReadEnvelope(a)) return Abort();
                if ((step_==1 || step_==29) && !RecordBeam(step_==1)) return Abort();
            }
            ++step_;
            return false;
        }
        if (step_<32 || sh.vh!=0x2FE59A541FEDD8A3ull || count!=4 ||
            !a.pretransformed || a.regs!=0x219 || sh.fixed_transform ||
            k.zen || k.has_ds || k.sten) return Abort();
        const bool add=k.blend && k.op==0x8006;
        if (step_==32) {
            if (sh.ph!=0x88AFD8B83A319C90ull || !half || !white || k.wmask!=8 ||
                !add || k.src!=0x306 || k.dst!=0x302 || !Screen(a,c,1,1)) return Abort();
            ++step_;
            return false;
        }
        if (!sourceIsTarget || k.wmask!=7) return Abort();
        if (step_==34) {
            if (sh.ph!=0x902AB913B2A4D4BBull || !half || k.blend ||
                !Transfer(a,c,720,480)) return Abort();
            ++step_;
            return false;
        }
        if (!full || !add || k.src!=0x302 || k.dst!=1 || !Transfer(a,c,360,240)) return Abort();
        if (step_==33 && sh.ph==0xAC09340953C41F21ull) {
            if (size_>=Capacity) return Abort();
            float maxColour=0;
            for (int i=0;i<3;++i) {
                pending_.colour[i]=colour_[i]*c.tfactor[i];
                if (!(pending_.colour[i]>=0 && pending_.colour[i]<=1)) return Abort();
                maxColour=std::max(maxColour,pending_.colour[i]);
            }
            pending_.intensity=colour_[3]*c.tfactor[3];
            if (!(maxColour>0 && pending_.intensity>0 && pending_.intensity<=1)) return Abort();
            lights_[size_++]=pending_;
            ++step_;
            skipSecond_=replace;
            return replace;
        }
        const bool suppress=step_==35 && sh.ph==0x04FC6DF6DFD28A98ull && skipSecond_ && replace;
        Abort();
        return suppress;
    }

private:
    std::array<Headlight,Capacity> lights_{};
    Headlight pending_{};
    uint32_t size_=0, step_=0;
    bool skipSecond_=false;
    float basis_[4][3]{}, radius_[2]{}, length_=0, colour_[4]{};

    bool Abort() noexcept { step_=0; skipSecond_=false; return false; }
    static float Dot(const float* a,const float* b) noexcept {
        return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    }
    static float Component(const DrawConstants& c,unsigned i,unsigned j) noexcept {
        // Use the same homogeneous view Z row as StreetLights.
        return j==2 ? c.wvp[12+i] : c.wv[4*j+i];
    }
    bool BeginLayer(const DrawConstants& c) noexcept {
        for (unsigned i=0;i<4;++i)
            for (unsigned j=0;j<3;++j) {
                const float f=Component(c,i,j);
                if (!std::isfinite(f)) return false;
                basis_[i][j]=f;
            }
        if (!step_) {
            pending_={};
            std::copy_n(basis_[3],3,pending_.position);
        }
        return street_detail::Distance2(basis_[3],pending_.position)<1e-6f;
    }
    bool SameLayer(const DrawConstants& c) const noexcept {
        for (unsigned i=0;i<4;++i)
            for (unsigned j=0;j<3;++j)
                if (basis_[i][j]!=Component(c,i,j)) return false;
        return true;
    }
    bool ReadEnvelope(const Assembled& a) noexcept {
        // The second shell extends further in all three axes. Measure it
        // from the active IA stream, never from a guest pointer or address.
        length_=radius_[0]=radius_[1]=0;
        bool apex=false;
        for (unsigned j=0;j<76;++j) {
            street_detail::Vertex v;
            if (!street_detail::Read(a,j,v) || !(v.p[2]<0)) return false;
            if (-v.p[2]<1.f) {
                if (std::abs(v.p[0])>.05f || std::abs(v.p[1])>.05f) return false;
                apex=true;
            } else {
                length_=std::max(length_,-v.p[2]);
                for (unsigned i=0;i<2;++i) radius_[i]=std::max(radius_[i],std::abs(v.p[i]));
            }
        }
        return apex && length_>30 && length_<34 && radius_[0]>19 && radius_[0]<22 &&
               radius_[1]>7 && radius_[1]<9;
    }
    bool RecordBeam(bool broad) noexcept {
        float* dir=broad ? pending_.broadDirection : pending_.direction;
        float& range=broad ? pending_.broadRange : pending_.range;
        const float dz=std::sqrt(Dot(basis_[2],basis_[2]));
        if (!(dz>.1f && dz<10)) return false;
        for (unsigned i=0;i<3;++i) dir[i]=-basis_[2][i]/dz;
        range=length_*dz;
        // Project each rim axis perpendicular to the transformed beam.
        // The model's aim tweak can introduce shear in the YZ plane.
        float slope[2];
        for (unsigned i=0;i<2;++i) {
            const float along=Dot(basis_[i],dir);
            const float sq=Dot(basis_[i],basis_[i])-along*along;
            if (!(sq>0 && sq<100)) return false;
            slope[i]=radius_[i]*std::sqrt(sq)/range;
            if (!(slope[i]>.005f && slope[i]<2)) return false;
        }
        (broad ? pending_.broadSlopeX : pending_.slopeX)=slope[0];
        (broad ? pending_.broadSlopeY : pending_.slopeY)=slope[1];
        return broad || Dot(pending_.broadDirection,dir)>.85f;
    }
    bool Screen(const Assembled& a,const DrawConstants& c,float u,float v) noexcept {
        for (unsigned i=0;i<4;++i) {
            street_detail::Vertex q;
            if (!street_detail::Read(a,i,q) || q.p[2]!=0 || q.p[3]!=1 ||
                q.p[0]!=((i&2) ? c.surf[0] : 0)-.5f || q.p[1]!=((i&1) ? c.surf[1] : 0)-.5f ||
                q.uv[0]!=((i&2) ? u : 0) || q.uv[1]!=((i&1) ? v : 0)) return false;
            if (!i) std::copy_n(q.colour,4,colour_);
            else if (!std::equal(colour_,colour_+4,q.colour)) return false;
        }
        return true;
    }
    bool Transfer(const Assembled& a,const DrawConstants& c,float u,float v) noexcept {
        return c.texsize[0][0]==u && c.texsize[0][1]==v && Screen(a,c,u,v);
    }
};
} // namespace gpu::mc3pc
