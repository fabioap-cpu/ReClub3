#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "gpu/mc3/remaster/WorldAxes.h"

namespace gpu::mc3pc {

// All motion transforms operate in metres in the positive-Z lighting view.
// They are rebuilt for each pair of cameras. No old colour buffer is sampled.
struct MotionPose {
    float center[3], halfWidth;
    float right[3], halfLength;
    float rear[3], clearance;
    float up[3], tireHalfWidth;
};
struct MotionTransform { float row[3][4]{}; };
struct MotionVehicle {
    MotionPose current{};
    MotionTransform previous{};
};
struct MotionUniforms {
    float ray[4]{}, depth[4]{}, oldRay[4]{};
    float width{}, height{}, shutter{}, radius{};
    MotionTransform camera{};
    uint32_t mask[36][4]{};
    MotionVehicle vehicle[12]{};
};
static_assert(sizeof(MotionPose)==64 && sizeof(MotionUniforms)==2032);

class MotionHistory {
public:
    struct View {
        uint64_t frame{};
        WorldAxes axes{};
        float rays[4]{}, depth[4]{};
        unsigned width{}, height{}, count{};
        MotionPose pose[12]{};
    };
    void Forget() { valid_=false; }
    uint32_t Pairs() const { return matched_; }

    // One shutter setting is shared by every refresh rate. Velocity is
    // measured in pixels per second. Centres, axes, pose counts and frame
    // dimensions are values, never borrowed pointers to a previous batch.
    bool Advance(MotionUniforms& out, const View& current, float seconds, float strength) {
        matched_=0;
        if (!current.axes.Valid() || !current.width || !current.height || current.count>12 ||
            !(std::abs(current.rays[0])>1e-4f && std::abs(current.rays[1])>1e-4f) ||
            !(strength>0) || !std::isfinite(strength)) {
            Forget();
            return false;
        }
        const bool pair = valid_ && Continuous(current,seconds);
        if (pair) {
            std::copy_n(current.rays,4,out.ray);
            std::copy_n(previous_.rays,4,out.oldRay);
            std::copy_n(current.depth,4,out.depth);
            out.width = float(current.width);
            out.height = float(current.height);
            out.shutter = std::min(strength,1.f) * std::min(5.f,1.05f/(86.f*seconds));
            out.radius = out.height*(34.f/1080.f);
            out.camera = Reproject(current.axes,previous_.axes);
            MatchVehicles(current,out,seconds);
        }
        valid_=true;
        previous_=current;
        return pair;
    }

    static MotionTransform Reproject(const WorldAxes& now,const WorldAxes& prior) {
        MotionTransform transform;
        const float origin[3]{now.x[3],now.y[3],now.z[3]};
        float translation[3];
        prior.ToView(origin,translation);
        for (int j=0;j<3;++j) transform.row[j][3]=translation[j];
        for (int column=0;column<3;++column) {
            float axis[3]{}, world[3], view[3];
            axis[column]=1;
            now.ToWorld(axis,world,0);
            prior.ToView(world,view,0);
            for (int j=0;j<3;++j) transform.row[j][column]=view[j];
        }
        return transform;
    }

private:
    View previous_{};
    bool valid_{};
    unsigned matched_{};

    static float Dot(const float* a,const float* b) {
        return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    }
    static float DistanceSquared(const float* a,const float* b) {
        float diff[]{a[0]-b[0],a[1]-b[1],a[2]-b[2]};
        return Dot(diff,diff);
    }
    static void Apply(const MotionTransform& t, const float* p, float* q, float w) {
        for(int i=0;i<3;++i) q[i]=Dot(t.row[i],p)+w*t.row[i][3];
    }
    bool Continuous(const View& view,float sec) const {
        if (view.frame!=previous_.frame+1 || view.width!=previous_.width || view.height!=previous_.height ||
            !(sec>.0002f && sec<.085f)) return false;
        for (unsigned i=0;i<2;++i)
            if (std::abs(1-view.rays[i]/previous_.rays[i])>.095f) return false;
        const auto rotation=Reproject(view.axes,previous_.axes);
        const float shift[]{rotation.row[0][3],rotation.row[1][3],rotation.row[2][3]};
        const float limit = 1.f + 145.f*sec;
        // Ignore camera cuts, map zooms and discontinuities in the clock.
        const float minTrace=1.f+2.f*std::cos(std::min(.34f,.074f+sec*5.1f));
        return rotation.row[0][0]+rotation.row[1][1]+rotation.row[2][2] > minTrace &&
               Dot(shift,shift)<limit*limit;
    }

    static MotionTransform RigidBody(const MotionPose& from,const MotionPose& to) {
        MotionTransform transform;
        for (int i=0;i<3;++i) {
            for (int j=0;j<3;++j) {
                transform.row[i][j]=to.right[i]*from.right[j]+to.rear[i]*from.rear[j]+
                                    to.up[i]*from.up[j];
            }
            transform.row[i][3]=to.center[i]-Dot(transform.row[i],from.center);
        }
        return transform;
    }

    void MatchVehicles(const View& view,MotionUniforms& out,float sec) {
        // Order is unstable as vehicles enter and leave view. Compare the
        // physical body in the old camera space, never a list index or colour.
        uint32_t used=0;
        for (unsigned i=0;i<view.count;++i) {
            const MotionPose& car=view.pose[i];
            auto& box=out.vehicle[i];
            box.current=car;
            float center[3],rear[3],up[3];
            Apply(out.camera,car.center,center,1);
            Apply(out.camera,car.rear,rear,0);
            Apply(out.camera,car.up,up,0);
            const float distance=.40f+118.f*sec;
            float best=distance*distance;
            int pick=-1;
            for (unsigned k=0;k<previous_.count;++k) {
                const auto& option=previous_.pose[k];
                if ((used&(1u<<k)) || std::abs(car.halfLength-option.halfLength)>.006f ||
                    std::abs(car.halfWidth-option.halfWidth)>.006f ||
                    Dot(rear,option.rear)<.925f || Dot(up,option.up)<.92f) continue;
                float score=DistanceSquared(center,option.center);
                if (score<best) { pick=int(k); best=score; }
            }
            if (pick>=0) {
                used|=(1u<<pick);
                box.previous=RigidBody(car,previous_.pose[pick]);
                ++matched_;
            } else {
                // A just-visible vehicle has no defensible speed yet.
                for (int axis=0;axis<3;++axis) box.previous.row[axis][axis]=1.f;
            }
        }
    }
};

} // namespace gpu::mc3pc
