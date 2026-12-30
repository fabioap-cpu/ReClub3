#pragma once

// Opt-in differential testing. No per-draw I/O or texture readback in normal play.
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <map>
#include <unordered_set>

namespace gpu::mc3pc {

inline bool Switch(const char* name) noexcept {
    const char* value = std::getenv(name);
    return value && value[0] == '1' && value[1] == '\0';
}

struct RenderAudit {
    const bool reference = Switch("MC3_RENDER_REFERENCE");
    const bool enabled = Switch("MC3_RENDER_AUDIT");
    const bool screen = Switch("MC3_RENDER_SCREEN");
    const bool unresolved = enabled && Switch("MC3_RENDER_UNRESOLVED");
    std::map<std::array<uint64_t,8>,uint64_t> unresolvedDraws;
    const bool captureMaterials = screen && Switch("MC3_RENDER_SURFACES");
    const bool identities = enabled && captureMaterials && Switch("MC3_RENDER_IDENTITY");
    std::unordered_set<uint64_t> seenSurfaces;
    std::ofstream surfaceList;
    const bool materialControl = captureMaterials && Switch("MC3_RENDER_MATERIAL_CONTROL");
    const bool csmControl = captureMaterials && Switch("MC3_RENDER_CSM_CONTROL");
    const bool solarControl = captureMaterials && Switch("MC3_RENDER_SOLAR_CONTROL");
    const bool lampControl = captureMaterials && Switch("MC3_RENDER_LAMP_CONTROL");
    const bool lensControl = captureMaterials && Switch("MC3_RENDER_LENS_CONTROL");
    const bool lampTimeline = enabled && Switch("MC3_RENDER_LAMP_TIMELINE");
    std::ofstream lampTrace;
    const bool motionControl = captureMaterials && Switch("MC3_RENDER_MOTION_CONTROL");
    const bool vehicle = Switch("MC3_CAPTURE_VEHICLE");
    const bool check = Switch("MC3_RENDER_CHECK");
    const bool captureProjection = check && Switch("MC3_RENDER_PROJECTION");
    std::array<uint64_t,3> lastMatrixFrame{};
    std::ofstream matrices;
    std::filesystem::path dir;
    std::ofstream totals, programs, uploads, mismatches;

    // Count only completed IA draws as geometry. The depth blit uses a screen triangle.
    struct Counters {
        uint64_t frames{}, requests{}, geometry{}, direct{}, converted{}, depthBlits{}, rejected{}, split{};
        uint64_t precompiledVS{}, precompiledPS{}, generatedVS{}, generatedPS{}, newCompiles{};
        uint64_t vertexUploads{}, constantUploads{}, uploadBytes{}, ringWaits{}, copies{}, readbacks{};
        uint64_t nativeGeometry{}, legacyGeometry{}, badChecks{};
        std::array<uint64_t, 6> imageLevels{};
        uint64_t packets{}, clears{}, checks{}, packetDepth{}, legacyClears{}, packetCopy{}, packetPresent{}, failedCopy{};
        uint64_t remasterFrames{}, failedMaterials{}, switches{};
        std::array<uint64_t, 16> materials{};
        uint64_t contactVehicles{}, contactWheels{};
        uint64_t lightCameras{}, lightSurfaces{}, lightBoundaries{}, litScenes{}, lightFailures{}, lightAllocations{};
        uint64_t csmTraffic{}, daylightSprites{}, retiredCarDecals{}, retiredTrafficShadows{}, unpoweredCones{}, csmFrames{}, csmDraws[4]{};
        std::array<uint64_t,3> analyticLampDraws{};
        uint64_t freewayAsphalt{}, alternateWater{}, matchedFixedCones{}, repeatedLampSprites{}, matchedBroadGlows{}, cachedLampSprites{}, reflectionFrames{}, reflectionHistoryFrames{}, froxelFrames{}, projectedLampCones{}, projectedLampHalos{}, nativeFixedCones{}, lateOwnedLampSprites{}, mapLampMasks{}, mapLampEmitters{}, originalLampHalos{}, originalLampCones{};
        uint64_t cloudSize{}, clockSample{}, clockFrames{}, daytimeFrames{}, lampPower{};
        uint64_t sceneConditions{}, fixtureMeshes{}, replacedSprites{}, fixtureEmitters{};
        uint64_t turfFrames{}, turfRoots{}, turfTriangles{}, turfClipped{}, turfLayouts{}, turfFailures{};
        uint64_t pavingBuilds{}, pavingSize{}, pavingMips{}, pavingDraws{};
        uint64_t hudBuilds{}, hudKinds{}, hudType{}, hudDials{}, hudMap{}, hudFailures{};
        uint64_t roomLayouts{}, gpsPointers{}, gpsArrows{}, hudLetters{};
        uint64_t motionResets{}, motionPairs{}, motionPasses{}, motionFailures{};
        uint64_t projectedBeams{}, replacedPasses{};
        uint64_t shadowTiles{}, shadowVehicles{}, shadowBuildings{}, shadowFailures{};
        uint64_t lightSets{}, litStreets{}, localFailures{}, streetLights{}, tailLights{}, headLights{}, directionalTails{}, brakeLights{};
    } count;
    explicit RenderAudit(const std::filesystem::path& exe) {
        if (!enabled && !screen) return;
        dir = exe / "render-audit";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (!enabled || ec) return;
        totals.open(dir / "counts.tsv");
        totals << "frame\trequests\tgeometry\tdirect\tconverted\tdepth_blits\trejected\tsplit"
                  "\tbaked_vs\tbaked_ps\tgenerated_vs\tgenerated_ps\tcompiles\tvc_uploads\tdc_uploads"
                  "\tbytes\twaits\tcopies\treadbacks\tnative_geometry\tlegacy_geometry\tbad_checks\tbc\tbgra\tmorton_bgra\tmorton_p8\tother\tlinear_converted\tpackets\tclears\tchecks\tpacket_depth\tlegacy_clears\tpacket_copy\tpacket_present\tfailed_copy"
                  "\tremaster_frames\tfailed_materials\tpaint\tglass\tmetal\tasphalt\tpavement\tkerb\tfacade\tsky\tvan_glass\tcompact_glass\tcity_surface\tplate\tgrass\twater\treserved_inferred\tvegetation\tswitches"
                  "\tlight_cameras\tlight_surfaces\tlight_boundaries\tlit_scenes\tlight_failures\tlight_allocations"
                  "\tlight_sets\tlit_streets\tlocal_failures\tstreet_lights\ttail_lights\thead_lights\tdirectional_tails\tbrake_lights\tcontact_vehicles\tcontact_wheels\tshadow_tiles\tshadow_vehicles\tshadow_buildings\tshadow_failures\tprojected_beams\treplaced_passes\tpaving_builds\tpaving_size\tpaving_mips\tpaving_draws\tturf_frames\tturf_roots\tturf_triangles\tturf_clipped\tturf_layout_errors\tturf_failures\tscene_conditions\tfixture_meshes\treplaced_sprites\tfixture_emitters\thud_builds\thud_kinds\thud_type\thud_dials\thud_map\troom_layouts\tgps_pointers\tgps_arrows\thud_letters\thud_failures\tmotion_resets\tmotion_pairs\tmotion_passes\tmotion_failures\tcloud_size\tclock_sample\tclock_frames\tday_frames\tlamp_power\tcsm_traffic\tdaylight_sprites\tcar_decals\ttraffic_shadows\tunpowered_cones\tcsm_frames\tcsm0\tcsm1\tcsm2\tcsm3\tanalytic_lamp_billboard\tanalytic_lamp_star\tanalytic_lamp_cone\tfreeway_asphalt\talternate_water\tmatched_fixed_cones\trepeated_lamp_sprites\tmatched_broad_glows\tcached_lamp_sprites\treflection_frames\treflection_history_frames\tfroxel_frames\tprojected_lamp_cones\tprojected_lamp_halos\tnative_fixed_cones\tlate_owned_lamp_sprites\tmap_lamp_masks\tmap_lamp_emitters\toriginal_lamp_halos\toriginal_lamp_cones\n";
        if (lampTimeline) {
            lampTrace.open(dir/"lamp-poses.tsv");
            lampTrace.precision(8);
            lampTrace<<"frame\tx\ty\tz\tview_x\tview_y\tview_z\tkind\tpower\tshadow\tshadow_fade\tu\tv\n";
        }
        if (identities) {
            surfaceList.open(dir / "surface-images.txt");
            surfaceList << std::hex;
        }
        if (captureProjection) {
            matrices.open(dir / "matrices.tsv");
            matrices.precision(9);
            matrices << "frame\tvh\tph\tx\ty\tw\th\tmin_z\tmax_z";
            for (auto prefix : {"wv", "wvp", "zparams", "surf", "projection"}) {
                const int n = prefix[0] == 's' || prefix[0] == 'z' ? 4 : 16;
                for (int i = 0; i < n; ++i) matrices << '\t' << prefix << i;
            }
            matrices << '\n';
        }
        if (check) {
            mismatches.open(dir / "mismatches.tsv");
            mismatches << "frame\tdraw\tstage\tbyte\tgot\texpected\n";
        }
        programs.open(dir / "programs.tsv");
        programs << "stage\tkey\tsource\tpath\tcanonical\n";
        uploads.open(dir / "uploads.tsv");
        uploads << "format\tmode\twidth\theight\tdepth\tface\tlevel\tpitch\n";
    }
    void Shader(const char* stage, uint64_t key, uint64_t source, const std::string* generated = nullptr, uint64_t canonical = 0) {
        if (!enabled) return;
        char line[128];
        std::snprintf(line, sizeof(line), "%s\t%016llX\t%016llX\t%s\t%016llX\n", stage,
                      static_cast<unsigned long long>(key), static_cast<unsigned long long>(source),
                      generated ? "generated" : "native", static_cast<unsigned long long>(canonical ? canonical : key));
        programs << line;
        if (generated) {
            char path[40];
            std::snprintf(path, sizeof(path), "%s_%016llX.hlsl", stage, static_cast<unsigned long long>(key));
            std::ofstream(dir / path, std::ios::binary) << *generated;
        }
    }
    template<class T> void Check(const char* stage, const T& got, const T& expected) {
        const auto* a = reinterpret_cast<const unsigned char*>(&got);
        const auto* b = reinterpret_cast<const unsigned char*>(&expected);
        if (!std::memcmp(a, b, sizeof(T))) return;
        if (++count.badChecks > 200) return;
        size_t index = 0;
        while (a[index] == b[index]) ++index;
        mismatches << count.frames << '\t' << count.geometry << '\t' << stage << '\t'
                   << index << '\t' << unsigned(a[index]) << '\t' << unsigned(b[index]) << '\n';
    }
    void RecordUnresolved(uint64_t vertex, uint64_t pixel, uint64_t base, uint64_t detail,
                          uint32_t prim, uint32_t depth, uint32_t src, uint32_t dst) {
        ++unresolvedDraws[{vertex, pixel, base, detail, prim, depth, src, dst}];
    }
    void Counts() {
        if (!enabled || !totals.is_open()) return;
        auto& n = count;
        totals << n.frames << '\t' << n.requests << '\t' << n.geometry << '\t' << n.direct << '\t'
               << n.converted << '\t' << n.depthBlits << '\t' << n.rejected << '\t' << n.split
               << '\t' << n.precompiledVS << '\t' << n.precompiledPS << '\t' << n.generatedVS
               << '\t' << n.generatedPS << '\t' << n.newCompiles << '\t' << n.vertexUploads
               << '\t' << n.constantUploads << '\t' << n.uploadBytes << '\t' << n.ringWaits
               << '\t' << n.copies << '\t' << n.readbacks << '\t' << n.nativeGeometry << '\t' << n.legacyGeometry << '\t' << n.badChecks;
        for (auto v : n.imageLevels) totals << '\t' << v;
        totals << '\t' << n.packets << '\t' << n.clears << '\t' << n.checks << '\t' << n.packetDepth << '\t' << n.legacyClears
               << '\t' << n.packetCopy << '\t' << n.packetPresent << '\t' << n.failedCopy
               << '\t' << n.remasterFrames << '\t' << n.failedMaterials;
        for (auto v : n.materials) totals << '\t' << v;
        totals << '\t' << n.switches << '\t' << n.lightCameras << '\t' << n.lightSurfaces
               << '\t' << n.lightBoundaries << '\t' << n.litScenes << '\t' << n.lightFailures
               << '\t' << n.lightAllocations << '\t' << n.lightSets << '\t' << n.litStreets << '\t' << n.localFailures
               << '\t' << n.streetLights << '\t' << n.tailLights << '\t' << n.headLights
               << '\t' << n.directionalTails << '\t' << n.brakeLights << '\t' << n.contactVehicles << '\t' << n.contactWheels
               << '\t' << n.shadowTiles << '\t' << n.shadowVehicles << '\t' << n.shadowBuildings
               << '\t' << n.shadowFailures << '\t' << n.projectedBeams << '\t' << n.replacedPasses
               << '\t' << n.pavingBuilds << '\t' << n.pavingSize << '\t' << n.pavingMips << '\t' << n.pavingDraws
               << '\t' << n.turfFrames << '\t' << n.turfRoots << '\t' << n.turfTriangles
               << '\t' << n.turfClipped << '\t' << n.turfLayouts << '\t' << n.turfFailures
               << '\t' << n.sceneConditions << '\t' << n.fixtureMeshes << '\t' << n.replacedSprites
               << '\t' << n.fixtureEmitters << '\t' << n.hudBuilds << '\t' << n.hudKinds << '\t' << n.hudType
               << '\t' << n.hudDials << '\t' << n.hudMap << '\t' << n.roomLayouts << '\t' << n.gpsPointers
               << '\t' << n.gpsArrows << '\t' << n.hudLetters << '\t' << n.hudFailures << '\t' << n.motionResets << '\t' << n.motionPairs
               << '\t' << n.motionPasses << '\t' << n.motionFailures
               << '\t' << n.cloudSize << '\t' << n.clockSample << '\t' << n.clockFrames << '\t' << n.daytimeFrames << '\t' << n.lampPower
               << '\t' << n.csmTraffic << '\t' << n.daylightSprites << '\t' << n.retiredCarDecals << '\t' << n.retiredTrafficShadows << '\t' << n.unpoweredCones << '\t' << n.csmFrames
               << '\t' << n.csmDraws[0] << '\t' << n.csmDraws[1] << '\t' << n.csmDraws[2] << '\t' << n.csmDraws[3];
        for (auto v : n.analyticLampDraws) totals << '\t' << v;
        totals << '\t' << n.freewayAsphalt << '\t' << n.alternateWater
               << '\t' << n.matchedFixedCones << '\t' << n.repeatedLampSprites
               << '\t' << n.matchedBroadGlows << '\t' << n.cachedLampSprites << '\t' << n.reflectionFrames
               << '\t' << n.reflectionHistoryFrames << '\t' << n.froxelFrames
               << '\t' << n.projectedLampCones << '\t' << n.projectedLampHalos
               << '\t' << n.nativeFixedCones << '\t' << n.lateOwnedLampSprites << '\t' << n.mapLampMasks << '\t' << n.mapLampEmitters << '\t' << n.originalLampHalos << '\t' << n.originalLampCones << std::endl;
        if (unresolved) {
            std::ofstream out(dir / "unresolved-draws.tsv");
            out << "vertex\tpixel\tbase\tdetail\tprimitive\tdepth_test\tsource_blend\tdest_blend\tdraws\n";
            for (const auto& [key, count] : unresolvedDraws) {
                for (auto value : key) out << std::hex << value << '\t';
                out << std::dec << count << '\n';
            }
        }
        if (check) mismatches.flush();
        if (captureProjection) matrices.flush();
        programs.flush();
        uploads.flush();
    }
    void Present() {
        if (enabled && ++count.frames % 120 == 0) Counts();
    }
    ~RenderAudit() { Counts(); }
};
}  // namespace gpu::mc3pc
