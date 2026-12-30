#pragma once

// MC3 Remaster. Observe the main scene's submitted draws only. Retain the
// resulting values for the same frame and camera, across the motion-blur pass.
#include "gpu/backend_common.h"
#include "gpu/mc3/remaster/SceneProjection.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace gpu::mc3pc {

// Eight float4 rows in the same +Z-forward camera frame as SceneProjection.
// The car faces -rear. Wheel points are at contact height, order FL FR RL RR.
// The last component of each wheel is its rolling radius in scene units.
struct VehicleContact {
    float center[3], halfWidth;
    float right[3], halfLength;
    float rear[3], clearance;
    float up[3], tireHalfWidth;
    float wheel[4][4];
};
static_assert(sizeof(VehicleContact) == 128);

namespace contact_detail {

struct Axle { float left, right, y, z; };
struct Dimensions {
    float halfWidth, halfLength, x, z, lower;
    Axle front, back;
};
struct Profile { uint64_t image; bool traffic; Dimensions bounds; };

// Derived scalar dimensions of model-relative collision boxes and wheel
// mounts. No scene positions, geometry, texture data or guest addresses.
// Sorted by level-zero texture identity, excluding ambiguous model bindings.
inline constexpr Profile profiles[] = {
    {0x069076D89D79E23Cull, false, {0.997501f, 2.219306f, -0.000383f, -0.174149f, 0.280997f, {-0.811463f, 0.811463f, 0.314774f, -1.357565f}, {-0.817415f, 0.817415f, 0.344594f, 1.357565f}}},
    {0x0B81407817C70719ull, false, {0.905694f, 2.138477f, -0.000384f, -0.008391f, 0.327949f, {-0.766097f, 0.766097f, 0.323659f, -1.315413f}, {-0.766097f, 0.766097f, 0.323659f, 1.315413f}}},
    {0x0CC1F97449476857ull, false, {1.012960f, 2.407697f, -0.000384f, 0.042960f, 0.391160f, {-0.847000f, 0.847000f, 0.375064f, -1.464255f}, {-0.847000f, 0.847000f, 0.398630f, 1.440688f}}},
    {0x0F2B71E5F75BF8D9ull, false, {0.930803f, 2.536145f, -0.000384f, 0.151533f, 0.300000f, {-0.756668f, 0.756668f, 0.341684f, -1.574775f}, {-0.752357f, 0.752357f, 0.341684f, 1.574775f}}},
    {0x12C284F4CFCB14B7ull, false, {0.859580f, 2.175514f, -0.000383f, 0.044757f, 0.326546f, {-0.717071f, 0.717071f, 0.316000f, -1.335629f}, {-0.697967f, 0.697967f, 0.316000f, 1.321905f}}},
    {0x16AACF510CCAC36Eull, false, {1.032868f, 2.147091f, -0.000383f, -0.012153f, 0.300000f, {-0.824205f, 0.824205f, 0.317528f, -1.411757f}, {-0.824205f, 0.824205f, 0.336489f, 1.411757f}}},
    {0x1B5A4333F682E18Aull, false, {0.858790f, 2.290589f, -0.000383f, 0.044391f, 0.351042f, {-0.645931f, 0.645900f, 0.341000f, -1.260400f}, {-0.661000f, 0.661000f, 0.341000f, 1.255800f}}},
    {0x235D2333FDC3C7FEull, false, {0.822596f, 1.872813f, -0.000384f, -0.034737f, 0.300000f, {-0.721229f, 0.721000f, 0.286360f, -1.146800f}, {-0.770000f, 0.770000f, 0.296760f, 1.148448f}}},
    {0x2B30F1EB22CB59FAull, false, {0.971053f, 2.184752f, -0.000437f, -0.108011f, 0.300000f, {-0.811435f, 0.811000f, 0.322225f, -1.277155f}, {-0.778326f, 0.778000f, 0.322225f, 1.277155f}}},
    {0x30C5A07A8ABE8BDCull, false, {1.000000f, 2.402938f, 0.000000f, -0.025416f, 0.420855f, {-0.849275f, 0.849275f, 0.436000f, -1.620533f}, {-0.852092f, 0.865422f, 0.436000f, 1.592013f}}},
    {0x3859E25D245DA8B5ull, false, {0.976591f, 2.398288f, -0.000383f, 0.013382f, 0.371064f, {-0.784446f, 0.784000f, 0.367885f, -1.450714f}, {-0.832452f, 0.832000f, 0.367885f, 1.450714f}}},
    {0x3EE48B29E53CAB44ull, false, {0.961132f, 2.408426f, -0.000383f, 0.025834f, 0.325574f, {-0.835400f, 0.835400f, 0.316500f, -1.343200f}, {-0.835400f, 0.835400f, 0.340400f, 1.330800f}}},
    {0x4054974361A764B3ull, false, {0.885140f, 2.430422f, -0.000383f, 0.059090f, 0.349189f, {-0.696300f, 0.696300f, 0.356500f, -1.504900f}, {-0.761000f, 0.761000f, 0.356500f, 1.504900f}}},
    {0x47EA855C38A39D53ull, false, {0.983027f, 2.754634f, -0.000383f, 0.131398f, 0.704430f, {-0.840400f, 0.840400f, 0.401000f, -1.663400f}, {-0.840400f, 0.840400f, 0.401000f, 1.672200f}}},
    {0x49955868CB3E9D49ull, false, {1.010188f, 2.809655f, -0.000383f, 0.176783f, 0.369918f, {-0.841800f, 0.841800f, 0.394800f, -1.776300f}, {-0.841800f, 0.841800f, 0.394800f, 1.776300f}}},
    {0x49C1E9AB0AB8BAE6ull, false, {0.891328f, 2.204603f, -0.000383f, 0.041755f, 0.332550f, {-0.736097f, 0.736097f, 0.334040f, -1.301929f}, {-0.736097f, 0.736097f, 0.334040f, 1.301929f}}},
    {0x49C48ACD6E0E8B8Full, false, {1.002167f, 2.595351f, -0.000383f, 0.023321f, 0.345818f, {-0.823678f, 0.823678f, 0.353213f, -1.692784f}, {-0.823678f, 0.823678f, 0.353213f, 1.692784f}}},
    {0x4B7AB73B21F1BD96ull, false, {0.956869f, 2.715239f, -0.000384f, 0.161891f, 0.337853f, {-0.772058f, 0.772000f, 0.337018f, -1.569355f}, {-0.772000f, 0.772000f, 0.337018f, 1.512110f}}},
    {0x4F98A7F1243032A0ull, false, {0.965773f, 2.283243f, -0.000450f, -0.044271f, 0.300000f, {-0.814461f, 0.814461f, 0.315087f, -1.332000f}, {-0.837104f, 0.837104f, 0.315087f, 1.332000f}}},
    {0x572C3B4DD053238Bull, false, {0.988519f, 2.294467f, -0.000384f, -0.003885f, 0.378078f, {-0.775668f, 0.775668f, 0.448415f, -1.529335f}, {-0.775668f, 0.775668f, 0.448415f, 1.529335f}}},
    {0x5AD6911A413BE68Dull, false, {0.880449f, 2.246360f, -0.000383f, -0.053635f, 0.300000f, {-0.698200f, 0.698200f, 0.273000f, -1.319700f}, {-0.698200f, 0.698200f, 0.323000f, 1.318300f}}},
    {0x5D2CA7828B14FB97ull, false, {0.989547f, 2.599118f, -0.000383f, 0.047086f, 0.339782f, {-0.822312f, 0.822312f, 0.344320f, -1.483717f}, {-0.807685f, 0.807685f, 0.344320f, 1.483717f}}},
    {0x5F3ED7E59163DDEEull, false, {0.879322f, 2.221407f, -0.000383f, 0.030630f, 0.321466f, {-0.736097f, 0.736097f, 0.323659f, -1.267464f}, {-0.736097f, 0.736097f, 0.323659f, 1.267464f}}},
    {0x60357532E2D76C73ull, false, {0.930803f, 2.536145f, -0.000384f, 0.151533f, 0.300000f, {-0.756668f, 0.756668f, 0.341684f, -1.574775f}, {-0.752357f, 0.752357f, 0.341684f, 1.574775f}}},
    {0x68F96A5E001796A2ull, false, {1.063043f, 2.247002f, -0.000383f, -0.056023f, 0.300000f, {-0.826807f, 0.826807f, 0.321154f, -1.364846f}, {-0.890863f, 0.890863f, 0.321154f, 1.364846f}}},
    {0x6BCD43D36997A8EBull, false, {1.017933f, 2.326530f, -0.000383f, 0.011097f, 0.300000f, {-0.824205f, 0.824205f, 0.317528f, -1.360000f}, {-0.824205f, 0.824205f, 0.318000f, 1.360000f}}},
    {0x7328CC06257269EFull, false, {0.903562f, 2.316262f, -0.000383f, 0.126709f, 0.300000f, {-0.729522f, 0.729522f, 0.351017f, -1.402789f}, {-0.713085f, 0.713085f, 0.351017f, 1.397609f}}},
    {0x7465210171C47550ull, false, {0.997179f, 2.218104f, -0.000384f, -0.122151f, 0.321716f, {-0.841999f, 0.841999f, 0.324795f, -1.412637f}, {-0.841999f, 0.841999f, 0.350006f, 1.387392f}}},
    {0x74AF4E842AC5A05Bull, false, {0.895000f, 2.297111f, 0.000000f, 0.048270f, 0.324475f, {-0.747496f, 0.747496f, 0.324475f, -1.331046f}, {-0.756645f, 0.756645f, 0.324475f, 1.331046f}}},
    {0x7692607E8FDA1A28ull, false, {1.017064f, 2.847815f, -0.000383f, 0.330499f, 0.300000f, {-0.825993f, 0.825993f, 0.345620f, -1.649713f}, {-0.825993f, 0.825993f, 0.345620f, 1.644500f}}},
    {0x7CE13E01120D30B1ull, false, {0.901235f, 2.287918f, -0.000383f, 0.052238f, 0.335106f, {-0.739282f, 0.739282f, 0.322000f, -1.385260f}, {-0.739282f, 0.739282f, 0.322000f, 1.384338f}}},
    {0x81CA288007F37ABDull, false, {0.951192f, 2.678450f, -0.000383f, 0.198197f, 0.300000f, {-0.736400f, 0.736400f, 0.319087f, -1.502992f}, {-0.736400f, 0.736400f, 0.319087f, 1.502992f}}},
    {0x8330EC900A5FFB85ull, false, {0.862962f, 2.280285f, -0.000383f, -0.025230f, 0.313693f, {-0.703483f, 0.703483f, 0.318000f, -1.364116f}, {-0.703483f, 0.703483f, 0.318000f, 1.376968f}}},
    {0x8581B0B19E1DECE1ull, false, {0.945395f, 2.212237f, -0.000383f, -0.049944f, 0.312584f, {-0.782739f, 0.782739f, 0.309167f, -1.321922f}, {-0.770955f, 0.770955f, 0.309167f, 1.282764f}}},
    {0x85A94D19E9DB937Bull, false, {0.863725f, 2.214724f, -0.000383f, 0.015849f, 0.300000f, {-0.730148f, 0.730000f, 0.315948f, -1.312939f}, {-0.730000f, 0.730000f, 0.327123f, 1.310718f}}},
    {0x8C08C57AB11EEF99ull, false, {0.942478f, 2.480314f, -0.000383f, 0.126693f, 0.329069f, {-0.759900f, 0.759900f, 0.329100f, -1.377000f}, {-0.762100f, 0.762100f, 0.329100f, 1.384400f}}},
    {0x8E835016C1C8E178ull, false, {0.983027f, 2.489377f, -0.000383f, 0.023793f, 0.428363f, {-0.837497f, 0.837497f, 0.401000f, -1.497900f}, {-0.837497f, 0.837497f, 0.401000f, 1.492000f}}},
    {0x989F1356DD9CA36Cull, true, {0.866838f, 2.155173f, 0.000000f, 0.103921f, 0.315299f, {-0.726020f, 0.726020f, 0.306694f, -1.362253f}, {-0.729983f, 0.729983f, 0.307329f, 1.368017f}}},
    {0xA50059CDC622C5C3ull, false, {0.999184f, 2.566424f, -0.000383f, 0.080247f, 0.300000f, {-0.858200f, 0.858200f, 0.335000f, -1.484600f}, {-0.858200f, 0.858200f, 0.335000f, 1.469100f}}},
    {0xA8E923CE019C3A80ull, false, {0.882245f, 2.504017f, -0.000383f, 0.120478f, 0.242553f, {-0.721000f, 0.721360f, 0.316313f, -1.414219f}, {-0.721000f, 0.721360f, 0.316313f, 1.430400f}}},
    {0xAF54134C99FE17A2ull, false, {0.962210f, 2.415201f, -0.000383f, 0.143503f, 0.337413f, {-0.760000f, 0.770000f, 0.340500f, -1.408619f}, {-0.770000f, 0.770000f, 0.340000f, 1.408619f}}},
    {0xB08961160EC3468Aull, false, {1.051723f, 2.567056f, -0.000383f, 0.148183f, 0.394851f, {-0.841993f, 0.842000f, 0.395856f, -1.521706f}, {-0.842000f, 0.842000f, 0.395856f, 1.521706f}}},
    {0xB2E2A3A8A1F88B5Dull, false, {0.949740f, 2.500699f, -0.000383f, 0.086876f, 0.300000f, {-0.775053f, 0.775053f, 0.361401f, -1.524305f}, {-0.775053f, 0.775053f, 0.361401f, 1.524305f}}},
    {0xB2F4D1D935716999ull, false, {0.971053f, 2.211860f, -0.000437f, 0.014813f, 0.345327f, {-0.801917f, 0.801917f, 0.354014f, -1.171489f}, {-0.846361f, 0.846360f, 0.354014f, 1.161199f}}},
    {0xC01551A2F731990Full, false, {0.965088f, 2.672924f, -0.000384f, 0.129787f, 0.300000f, {-0.751900f, 0.751900f, 0.349987f, -1.531000f}, {-0.710200f, 0.710200f, 0.349987f, 1.514500f}}},
    {0xC0A3A3B279802C3Dull, false, {0.956869f, 2.715239f, -0.000384f, 0.161891f, 0.337853f, {-0.794190f, 0.794190f, 0.337018f, -1.569299f}, {-0.785353f, 0.785353f, 0.337018f, 1.512121f}}},
    {0xC15A6B31E3DB2F05ull, false, {0.956716f, 2.526832f, -0.000383f, 0.145937f, 0.344140f, {-0.800200f, 0.800200f, 0.356475f, -1.509000f}, {-0.800200f, 0.800200f, 0.356475f, 1.509000f}}},
    {0xC2B48BDFF264FC47ull, false, {0.948433f, 2.144305f, -0.000383f, -0.098029f, 0.338506f, {-0.773099f, 0.773099f, 0.336918f, -1.479000f}, {-0.850293f, 0.850000f, 0.364362f, 1.362000f}}},
    {0xC648D057AC3105CEull, false, {0.916470f, 2.162890f, -0.000384f, -0.000597f, 0.300000f, {-0.739754f, 0.739753f, 0.354397f, -1.349037f}, {-0.766052f, 0.766052f, 0.354397f, 1.349037f}}},
    {0xC861CB12FCB4D2A2ull, false, {0.926633f, 2.432012f, -0.000383f, 0.076117f, 0.349974f, {-0.766535f, 0.766534f, 0.324000f, -1.442833f}, {-0.785080f, 0.785082f, 0.324000f, 1.442833f}}},
    {0xCA73A3E370F1238Full, false, {0.956869f, 2.715239f, -0.000384f, 0.161891f, 0.337853f, {-0.794190f, 0.794190f, 0.337018f, -1.569299f}, {-0.785353f, 0.785353f, 0.337018f, 1.512121f}}},
    {0xD09136CA2CABADE3ull, false, {0.883361f, 2.400458f, -0.000383f, 0.117945f, 0.300000f, {-0.763309f, 0.763309f, 0.331692f, -1.366761f}, {-0.763309f, 0.763309f, 0.331692f, 1.366761f}}},
    {0xD36AE0BBE9EB82DEull, false, {0.956869f, 2.715239f, -0.000384f, 0.161891f, 0.337853f, {-0.794190f, 0.794190f, 0.337018f, -1.569299f}, {-0.785353f, 0.785353f, 0.337018f, 1.512121f}}},
    {0xD4225951A2C9C1DBull, false, {0.984210f, 2.367686f, -0.000383f, 0.061943f, 0.341265f, {-0.811463f, 0.811463f, 0.339321f, -1.421347f}, {-0.817415f, 0.817415f, 0.353970f, 1.411997f}}},
    {0xDC2E0D26F71C8B22ull, false, {1.107281f, 2.285268f, 0.000000f, 0.128059f, 0.418889f, {-0.887184f, 0.887184f, 0.437353f, -1.609418f}, {-0.897879f, 0.897879f, 0.436000f, 1.622158f}}},
    {0xE2068CA64460FA0Full, false, {1.020368f, 2.625462f, -0.000383f, 0.180979f, 0.360712f, {-0.825800f, 0.825800f, 0.381400f, -1.504184f}, {-0.825800f, 0.825800f, 0.381400f, 1.504184f}}},
    {0xE29D7AA4A2729399ull, false, {0.949740f, 2.500699f, -0.000383f, 0.086876f, 0.300000f, {-0.775053f, 0.775053f, 0.361401f, -1.524305f}, {-0.775053f, 0.775053f, 0.361401f, 1.524305f}}},
    {0xE3F5C531504DF674ull, true, {0.953764f, 2.523355f, 0.000000f, 0.106530f, 0.312982f, {-0.806799f, 0.804310f, 0.356518f, -1.632465f}, {-0.810762f, 0.810763f, 0.357201f, 1.636195f}}},
    {0xE4878AD4EFDF5EDCull, false, {0.963468f, 2.453723f, -0.000383f, 0.096956f, 0.342949f, {-0.783945f, 0.783945f, 0.315736f, -1.434448f}, {-0.793162f, 0.793162f, 0.315736f, 1.448559f}}},
    {0xE7DF8AF415B35D9Aull, false, {1.040089f, 2.266353f, -0.000383f, 0.155177f, 0.331556f, {-0.822389f, 0.821079f, 0.346179f, -1.315612f}, {-0.825259f, 0.825259f, 0.345000f, 1.288282f}}},
    {0xEEE991D580ECC6B6ull, false, {0.913304f, 2.602852f, -0.000384f, 0.325073f, 0.300000f, {-0.753700f, 0.753700f, 0.315900f, -1.499112f}, {-0.753700f, 0.753700f, 0.315900f, 1.445685f}}},
    {0xEFDB243F3D012DD7ull, false, {0.938843f, 2.236251f, -0.000383f, 0.035668f, 0.300000f, {-0.793800f, 0.793800f, 0.310500f, -1.263821f}, {-0.793800f, 0.793800f, 0.308100f, 1.263821f}}},
    {0xF627F3EFED922324ull, true, {0.787315f, 2.471309f, 0.000000f, 0.233960f, 0.378782f, {-0.690000f, 0.690000f, 0.387700f, -1.600000f}, {-0.690000f, 0.690000f, 0.387700f, 1.600000f}}},
    {0xF76EB54B6025EEB3ull, false, {0.919683f, 2.275773f, -0.000383f, 0.036427f, 0.266981f, {-0.767051f, 0.767051f, 0.332815f, -1.425000f}, {-0.767051f, 0.767051f, 0.332815f, 1.425000f}}},
};

inline const Profile* Lookup(uint64_t image) noexcept {
    const auto* p = std::lower_bound(std::begin(profiles),std::end(profiles),image,
                                    [](const Profile& a,uint64_t id) { return a.image < id; });
    return p != std::end(profiles) && p->image == image ? p : nullptr;
}

struct Vec {
    float x,y,z;
    Vec operator+(const Vec& p) const noexcept { return {x+p.x,y+p.y,z+p.z}; }
    Vec operator-(const Vec& p) const noexcept { return {x-p.x,y-p.y,z-p.z}; }
    Vec operator*(float f) const noexcept { return {x*f,y*f,z*f}; }
    float Dot(Vec p) const noexcept { return x*p.x+y*p.y+z*p.z; }
    float Norm2() const noexcept { return Dot(*this); }
    bool Finite() const noexcept { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
    void Store(float* p) const noexcept { p[0]=x; p[1]=y; p[2]=z; }
};

struct Pose {
    Vec right, up, rear, origin;

    // MC3's two vehicle programs both compute X,Y,W by dotting local
    // homogeneous position with vc[100], vc[101], vc[103]. Undo projection
    // for the translation and all three basis columns, allowing a lens shift.
    bool Read(const SceneProjection& camera, const VertexConstants& vc) noexcept {
        const auto* r=camera.rays;
        if (!(r[0] > 0 && r[1] < 0)) return false;
        const auto column = [&](unsigned i) {
            const float w=vc[103][i];
            return Vec{.5f*r[0]*(vc[100][i]+w)+r[2]*w,.5f*r[1]*(w-vc[101][i])+r[3]*w,w};
        };
        right=column(0); up=column(1); rear=column(2); origin=column(3);
        return origin.Finite() && right.Finite() && up.Finite() && rear.Finite();
    }
    bool Body() const noexcept {
        if (up.y < .25f) return false; // no chassis shadow for overturned cars
        const Vec cross{right.y*up.z-right.z*up.y,right.z*up.x-right.x*up.z,right.x*up.y-right.y*up.x};
        return std::abs(right.Norm2()-1)<.01f && std::abs(up.Norm2()-1)<.01f &&
               std::abs(rear.Norm2()-1)<.01f && std::abs(right.Dot(up))<.01f &&
               std::abs(right.Dot(rear))<.01f && std::abs(up.Dot(rear))<.01f &&
               cross.Dot(rear)<-.99f;
    }
    bool Same(const Pose& other) const noexcept {
        return (origin-other.origin).Norm2()<.0001f && (right-other.right).Norm2()<.0001f &&
               (up-other.up).Norm2()<.0001f && (rear-other.rear).Norm2()<.0001f;
    }
    Vec Point(float x,float y,float z) const noexcept {
        return origin + right*x + up*y + rear*z;
    }
};
struct Wheel { Vec hub; float radius, halfWidth; };
struct Body { Pose pose; const Profile* profile; };

} // namespace contact_detail

class VehicleContactList {
    using Body = contact_detail::Body;
    using Pose = contact_detail::Pose;
    using Vec = contact_detail::Vec;
    using Wheel = contact_detail::Wheel;

public:
    static constexpr uint32_t Capacity = 12;
    void Clear() noexcept { size_ = bodyCount_ = wheelCount_ = 0; }
    uint32_t Size() const noexcept { return size_; }
    const VehicleContact* Data() const noexcept { return contacts_.data(); }
    uint32_t LiveWheels(uint32_t i) const noexcept { return i<size_ ? masks_[i] : 0; }

    void Observe(const SceneProjection& camera, const DrawShaders& sh, const PsoKey& k, const VertexConstants& vc,
                 const DrawConstants& c, uint64_t image, uint32_t prim, uint32_t count) noexcept {
        constexpr uint64_t carVS=0x8CF24BDC4CA71937ull, trafficVS=0xD0F2E656BB8639B4ull;
        if ((sh.vh!=carVS && sh.vh!=trafficVS) || !sh.prog || sh.sprite || sh.quad || prim!=6 || count<3 ||
            !k.has_ds || !k.has_rt || !k.zen || !k.zwrite || k.zfunc!=0x203 || k.cull!=1 ||
            c.surf[0]!=720 || c.surf[1]!=480) return;
        const auto matchSize=[&](float w,float h) { return c.texsize[0][0]==w && c.texsize[0][1]==h; };
        const bool axle=sh.vh==carVS && sh.ph==0xAF736B8F1F268ED5ull && !k.blend && k.wmask==15 &&
                        count==245 && matchSize(256,256) &&
                        (image==0xA37D47E791B7E20Bull || image==0xF4BF869465DD49F5ull);
        const bool traffic=sh.vh==trafficVS && sh.ph==0x65EB947A376EE4BEull && k.blend && k.op==0x8006 &&
                           k.src==0x303 && k.dst==0x302 && k.wmask==15 && matchSize(256,128);
        const bool transparent=sh.vh==carVS && k.blend && k.op==0x8006 && k.src==0x302 && k.dst==0x303;
        const bool trim=transparent && sh.ph==0xD6325EA57E29049Aull && k.wmask==15 && matchSize(256,256);
        const bool glass=transparent && sh.ph==0x8C642A35F6609269ull && k.wmask==7 &&
                         image==0x05EEB79DC3F3D6D6ull && matchSize(8,8);
        if (!axle && !traffic && !trim && !glass) return;
        Pose pose;
        if (!pose.Read(camera,vc)) return;
        if (axle) {
            ObserveWheel(pose);
            return;
        }
        if (!pose.Body()) return;
        if (glass) {
            // Moving doors, detachable lamps and loose panels can use the
            // same atlas. Only accept the frame shared by trim and glazing.
            for (unsigned i=0;i<bodyCount_;++i)
                if (bodies_[i].pose.Same(pose)) Commit(bodies_[i]);
            return;
        }
        const auto* profile=contact_detail::Lookup(image);
        if (!profile || profile->traffic!=traffic) return;
        const float reach=profile->bounds.halfLength+profile->bounds.halfWidth;
        if (pose.origin.z + reach<=0) return;
        if (traffic) {
            // Traffic glass is painted into the body atlas. This draw
            // contains its complete shell, without a separate glass pass.
            Commit({pose,profile});
            return;
        }
        for (unsigned i=0;i<bodyCount_;++i)
            if (bodies_[i].pose.Same(pose)) return;
        if (bodyCount_<bodies_.size()) bodies_[bodyCount_++]={pose,profile};
    }

private:
    // These are all reset by their counts at frame start. No queue pointers
    // or shader resources are retained. Profile pointers address static data.
    std::array<Body,48> bodies_{};
    std::array<Wheel,64> wheels_{};
    std::array<VehicleContact,Capacity> contacts_{};
    std::array<uint32_t,Capacity> masks_{};
    std::array<float,Capacity> distance_{};
    uint32_t size_=0, bodyCount_=0, wheelCount_=0;

    void ObserveWheel(const Pose& p) noexcept {
        // The tire's local rolling surface has radius 0.5. The active
        // transform carries size, spin, steering and suspension displacement.
        const float sy=std::sqrt(p.up.Norm2()), sz=std::sqrt(p.rear.Norm2());
        const float radius=.25f*(sy+sz), width=.25f*std::sqrt(p.right.Norm2());
        if (!(radius>.15f && radius<.9f && width>.03f && width<.45f && std::abs(sy-sz)<.02f &&
              std::abs(p.up.Dot(p.rear))<.02f && p.origin.z+radius>0)) return;
        if (wheelCount_<wheels_.size()) wheels_[wheelCount_++]={p.origin,radius,width};
    }

    const Wheel* FindWheel(Vec mount) const noexcept {
        const Wheel* result=nullptr;
        float best=.35f*.35f;
        for (unsigned j=0;j<wheelCount_;++j) {
            const float d=(wheels_[j].hub-mount).Norm2();
            if (d<best) { result=&wheels_[j]; best=d; }
        }
        return result;
    }

    void Commit(const Body& body) noexcept {
        const auto& p=body.pose;
        const auto& d=body.profile->bounds;
        const float distance=p.origin.Norm2();
        const auto center=p.Point(d.x,0,d.z);
        uint32_t farthest=0;
        for (uint32_t i=0;i<size_;++i) {
            const auto& c=contacts_[i];
            const Vec prior{c.center[0],c.center[1],c.center[2]};
            if ((prior-center).Norm2()<.16f) return;
            if (distance_[i]>distance_[farthest]) farthest=i;
        }
        if (size_==Capacity && distance>=distance_[farthest]) return;
        const unsigned dst=size_==Capacity ? farthest : size_++;
        distance_[dst]=distance;
        auto& car=contacts_[dst];
        car.halfWidth=d.halfWidth;
        car.halfLength=d.halfLength;
        p.right.Store(car.right);
        p.rear.Store(car.rear);
        p.up.Store(car.up);
        masks_[dst]=0;
        float plane=0, tire=0;
        for (unsigned axle=0;axle<2;++axle) {
            const auto& a=axle ? d.back : d.front;
            const Vec mounts[]{p.Point(a.left,a.y,a.z),p.Point(a.right,a.y,a.z)};
            const Wheel* measured[]{FindWheel(mounts[0]),FindWheel(mounts[1])};
            for (unsigned side=0;side<2;++side) {
                const unsigned i=2*axle+side;
                const Wheel* match=measured[side];
                const Wheel* sameAxle=match ? match : measured[side^1];
                // A culled wheel still has its axle's scale. An axle without
                // any active draw uses the model's nominal contact plane.
                const float radius=sameAxle ? sameAxle->radius : a.y;
                const float extent=side ? d.halfWidth-a.right : d.halfWidth+a.left;
                tire+=sameAxle ? sameAxle->halfWidth : std::clamp(extent,.04f,.35f);
                const Vec hub=match ? match->hub : mounts[side];
                if (match) masks_[dst]|=1u<<i;
                const Vec contact=hub-p.up*radius;
                contact.Store(car.wheel[i]);
                car.wheel[i][3]=radius;
                plane+=(contact-p.origin).Dot(p.up);
            }
        }
        plane*=.25f;
        car.tireHalfWidth=.25f*tire;
        car.clearance=std::max(0.f,d.lower-plane);
        (center+p.up*plane).Store(car.center);
    }
};

} // namespace gpu::mc3pc
