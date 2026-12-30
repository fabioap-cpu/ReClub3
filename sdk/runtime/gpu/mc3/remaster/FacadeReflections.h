#pragma once
#include "gpu/mc3/remaster/ShadowGeometry.h"
#include "gpu/mc3/remaster/StreetFinishes.h"
#include "gpu/mc3/remaster/WorldAxes.h"

namespace gpu::mc3pc {

// A coarse world-space representation of observed planar facades. Geometry
// and its orientation come from real submitted vertices. No guest pointers,
// GPU upload addresses or screen colour persist in this cache.
struct FacadeReflection {
    float centre[3], halfWidth;
    float normal[3], halfHeight;
    float tint[3], windows;
};
static_assert(sizeof(FacadeReflection) == 48);

// Low-frequency incident radiance sampled on a world-aligned grid. Each
// horizontal axis carries diffuse RGB and window coverage independently.
struct ReflectionProbe {
    float xz[4];
    float lobes[4][4];
    float confidence[4];
};
static_assert(sizeof(ReflectionProbe) == 96);

class FacadeReflections {
    static float Dot(const float* a, const float* b) noexcept {
        return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    }
    static float DistanceSquared(const float* a, const float* b) noexcept {
        const float x=a[0]-b[0], y=a[1]-b[1], z=a[2]-b[2];
        return x*x+y*y+z*z;
    }
    struct Record { FacadeReflection card{}; uint64_t frame{}; };
    std::array<Record,96> stored_{};
    std::array<bool,96> dirty_{};
    unsigned city_ = ~0u;

public:
    static constexpr unsigned Capacity = 16;
    static constexpr unsigned Columns=12, Rows=8, Tile=64;
    void Clear() noexcept { stored_ = {}; dirty_.fill(true); city_ = ~0u; }
    bool NeedsClear(unsigned slot) const noexcept { return dirty_[slot]; }
    void Cleared() noexcept { dirty_.fill(false); }

    void Observe(const Assembled& draw, const DrawConstants& dc, const WorldAxes& axes,
                 CityFinish finish, unsigned city, uint64_t frame) noexcept {
        if (!axes.Valid() || finish < CityFinish::UpperBlock || draw.pretransformed ||
            !(draw.regs&1u)) return;
        const unsigned count=draw.index_count ? draw.index_count : draw.draw_count;
        if(count<4 || count>128) return;
        const auto& position=draw.elements[0];
        if (position.buffer>=draw.buffer_count ||
            (position.format!=DXGI_FORMAT_R32G32B32_FLOAT && position.format!=DXGI_FORMAT_R32G32B32A32_FLOAT)) return;
        const auto& buffer=draw.buffers[position.buffer];
        if (!buffer.src || uint64_t(draw.vertex_count-1)*buffer.stride+position.offset+12>buffer.bytes) return;
        if (city!=city_) { Clear(); city_=city; }

        std::array<std::array<float,3>,128> points;
        for (unsigned i=0;i<count;++i) {
            uint32_t vertex;
            if(!shadow_detail::Index(draw,i,vertex))return;
            float local[3];
            std::memcpy(local,buffer.src+size_t(vertex)*buffer.stride+position.offset,12);
            float view[3];
            for (unsigned j=0;j<3;++j) {
                const float* m=dc.wv+4*j;
                view[j]=Dot(local,m)+m[3];
            }
            view[2]=-view[2];
            axes.ToWorld(view,points[i].data());
            for(float value:points[i]) if(!std::isfinite(value)) return;
        }
        const auto& seed=points[0];
        float tangent[3]{};
        float length2=0;
        for(unsigned i=1;i<count;++i) {
            const float dx=points[i][0]-seed[0], dz=points[i][2]-seed[2];
            const float span=dx*dx+dz*dz;
            if(span>length2) { tangent[0]=dx;tangent[2]=dz;length2=span; }
        }
        if(length2<5) return;
        const float scale=1/std::sqrt(length2);
        tangent[0]*=scale;
        tangent[2]*=scale;
        if(tangent[0]<0 || (tangent[0]==0 && tangent[2]<0)) {
            tangent[0]=-tangent[0];tangent[2]=-tangent[2];
        }
        const float normal[]{-tangent[2],0,tangent[0]};
        const float plane=Dot(seed.data(),normal);
        float left=Dot(seed.data(),tangent),right=left,low=seed[1],high=low;
        for(unsigned i=1;i<count;++i) {
            const auto& point=points[i];
            if (std::abs(Dot(point.data(),normal)-plane)>.23f) return;
            const float across=Dot(point.data(),tangent);
            left=std::min(left,across); right=std::max(right,across);
            low=std::min(low,point[1]); high=std::max(high,point[1]);
        }
        if (right-left<2.2f || high-low<2.2f) return;
        const float across=(left+right)*.5f;
        const bool brick=finish==CityFinish::UpperBlock || finish==CityFinish::LowerBlock;
        FacadeReflection card{{plane*normal[0]+across*tangent[0],(low+high)*.5f,
                               plane*normal[2]+across*tangent[2]},(right-left)*.5f,
                              {normal[0],0,normal[2]},(high-low)*.5f,
                              {brick?.26f:.30f,brick?.13f:.29f,brick?.075f:.26f},
                              finish==CityFinish::Stucco || finish==CityFinish::UnmappedFacade ? 0.f : .82f};
        unsigned oldest=0;
        for(unsigned i=0;i<stored_.size();++i) {
            auto& record=stored_[i];
            if(record.frame && DistanceSquared(card.centre,record.card.centre)<.65f*.65f &&
               std::abs(card.halfWidth-record.card.halfWidth)<.65f &&
               std::abs(card.halfHeight-record.card.halfHeight)<.65f) {
                record.frame=frame;return;
            }
            if(record.frame<stored_[oldest].frame) oldest=i;
        }
        stored_[oldest]={card,frame};
        dirty_[oldest]=true;
    }

    unsigned Fill(FacadeReflection (&out)[Capacity],ReflectionProbe (&probes)[4],float (&slots)[Capacity/4][4],const WorldAxes& axes,
                  unsigned city,uint64_t frame) const noexcept {
        if(city != city_ || !axes.Valid()) return 0;
        const float eye[]{axes.x[3],axes.y[3],axes.z[3]};
        constexpr float cell=36.f;
        const float baseX=(std::floor(eye[0]/cell-.5f)+.5f)*cell;
        const float baseZ=(std::floor(eye[2]/cell-.5f)+.5f)*cell;
        for (unsigned i=0;i<4;++i) {
            probes[i].xz[0]=baseX+float(i&1)*cell;
            probes[i].xz[1]=baseZ+float(i>>1)*cell;
        }
        float weights[4][4]{};
        std::array<float,Capacity> distance;
        distance.fill(120.f*120.f);
        unsigned size=0;
        for (unsigned slot=0;slot<stored_.size();++slot) {
            const auto& record=stored_[slot];
            if(!record.frame || frame-record.frame>=1800) continue;
            const auto& card=record.card;
            const float history=std::min(1.f,float(1800-(frame-record.frame))/480.f);
            const float area=card.halfWidth*card.halfHeight;
            for (unsigned i=0;i<4;++i) {
                auto& probe=probes[i];
                const float dx=card.centre[0]-probe.xz[0], dz=card.centre[2]-probe.xz[1];
                const float d2=dx*dx+dz*dz;
                if(d2>=104.f*104.f) continue;
                const float inverse=1/std::sqrt(std::max(d2,1.f));
                const float facing=std::abs(dx*card.normal[0]+dz*card.normal[2])*inverse;
                const float distanceFade=1-d2/(104.f*104.f);
                const float weight=std::min(1.f,area/(50.f+d2))*
                    (.16f+.84f*facing)*distanceFade*distanceFade*history;
                const float axis[]{dx*inverse,-dx*inverse,dz*inverse,-dz*inverse};
                for (unsigned j=0;j<4;++j) {
                    const float cosine=std::max(0.f,axis[j]);
                    const float influence=weight*(.10f+cosine*cosine*.90f);
                    for(unsigned k=0;k<3;++k) probe.lobes[j][k]+=influence*card.tint[k];
                    probe.lobes[j][3]+=influence*card.windows;
                    weights[i][j]+=influence;
                }
            }
            float score=DistanceSquared(eye,card.centre)/(1.f+.014f*area);
            for(unsigned i=0;i<Capacity;++i) {
                if(score>=distance[i]) continue;
                auto copy=card;
                axes.ToView(card.centre,copy.centre);
                axes.ToView(card.normal,copy.normal,0);
                for(unsigned j=Capacity-1;j>i;--j) {
                    out[j]=out[j-1];distance[j]=distance[j-1];
                    slots[j/4][j%4]=slots[(j-1)/4][(j-1)%4];
                }
                slots[i/4][i%4]=float(slot+1);
                out[i]=copy;distance[i]=score;
                size=std::min(Capacity,size+1);break;
            }
        }
        for (unsigned i=0;i<4;++i) {
            for (unsigned j=0;j<4;++j) {
                const float weight=weights[i][j];
                if(weight<=0) continue;
                for(auto& channel:probes[i].lobes[j]) channel/=weight;
                probes[i].confidence[j]=weight/(.28f+weight);
            }
        }
        return size;
    }
};

} // namespace gpu::mc3pc
