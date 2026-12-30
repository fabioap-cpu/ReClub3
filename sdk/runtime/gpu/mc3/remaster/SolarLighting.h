#pragma once
#include "gpu/mc3/remaster/EnvironmentLighting.h"
#include <algorithm>
#include <cmath>

namespace gpu::mc3pc {
// AGE supplies a bank of three environments per weather per city. The
// extra high-sun interval is a Remaster material input, never a game state.
struct SolarLighting {
    EnvironmentLighting environment{};
    float altitude = 0, daylight = 0, lamps = 1, night = 1;
    static float ease(float a,float b,float value) noexcept {
        float t=std::clamp((value-a)/(b-a),0.f,1.f);
        return t*t*(3-2*t);
    }
    static const EnvironmentLighting& anchor(const EnvironmentLighting& scene, EnvironmentHour hour,
                                              EnvironmentWeather weather) noexcept {
        for(const auto& e:environment_detail::profiles)
            if(e.city==scene.city && e.weather==weather && e.hour==hour)return e;
        return scene;
    }
    void evaluate(const EnvironmentLighting& scene, uint32_t sample) noexcept {
        environment=scene;
        if(!sample){
            altitude=daylight=0;
            lamps=1;
            night=scene.hour==EnvironmentHour::Midnight ? 1.f:0.f;
            return;
        }
        const float angle=float((sample-1u)*(6.283185307179586/86400000.0));
        const float east=std::sin(angle);
        altitude=-std::cos(angle);
        const auto& dawn=anchor(scene,EnvironmentHour::Dawn,EnvironmentWeather::Clear);
        const auto& twilight=anchor(scene,east>=0?EnvironmentHour::Dawn:EnvironmentHour::Dusk,scene.weather);
        const auto& dark=anchor(scene,EnvironmentHour::Midnight,scene.weather);
        const float cloud=scene.weather==EnvironmentWeather::Clear?0.f:
                          scene.weather==EnvironmentWeather::Cloudy?.62f:1.f;
        const float morning=ease(-.25f,.09f,altitude);
        const float noon=ease(.01f,.55f,altitude);
        daylight=ease(-.17f,.38f,altitude);
        night=1-morning;
        lamps=1-ease(-.08f,.18f,altitude);
        // Keep the azimuth of the local dawn. A tilted orbit avoids a
        // singular shadow basis at noon. A rising moon takes the night arc.
        const float len=std::max(.0001f,std::hypot(dawn.direction[0],dawn.direction[2]));
        const float x=dawn.direction[0]/len,z=dawn.direction[2]/len;
        const float bend=.45f*altitude;
        const float vertical=std::sqrt(.009f + altitude*altitude*.7975f);
        const float inv=1.f/std::sqrt(east*east+bend*bend+vertical*vertical);
        environment.direction[0]=(east*x - bend*z)*inv;
        environment.direction[1]=-vertical*inv;
        environment.direction[2]=(east*z + bend*x)*inv;

        const auto blend=[&](float a,float b,float c){
            const float edge=a+(b-a)*morning;
            return edge+(c-edge)*noon;
        };
        // Linear radiance reaching diffuse, glass and clear-coat lobes.
        constexpr float sun[3]={1.42f,1.30f,1.12f}, overcast[3]={.28f,.31f,.34f};
        constexpr float sky[3]={.67f,.77f,.92f}, haze[3]={.68f,.78f,.88f};
        constexpr float horizon[3]={.79f,.58f,.39f};
        for(int j=0;j<3;++j) {
            environment.ambient[j]=blend(dark.ambient[j],twilight.ambient[j],sky[j]*(1-.22f*cloud));
            environment.directionalColour[j]=blend(dark.directionalColour[j],twilight.directionalColour[j],
                                                   sun[j]+(overcast[j]-sun[j])*cloud);
            const float edgeFog=.31f*twilight.fogColour[j]+.69f*horizon[j];
            environment.fogColour[j]=blend(dark.fogColour[j],edgeFog,haze[j]*(1-.27f*cloud));
        }
        environment.fogEnd=blend(dark.fogEnd,twilight.fogEnd,1600.f-875.f*cloud);
        environment.glowIntensity=lamps*std::max(.48f,dark.glowIntensity);
        environment.glowSize=blend(dark.glowSize,twilight.glowSize,.28f);
        environment.globalLightMod=blend(dark.globalLightMod,twilight.globalLightMod,1.f);
        environment.roadShininess=blend(dark.roadShininess,twilight.roadShininess,.45f+cloud*.40f);
    }
};
}
