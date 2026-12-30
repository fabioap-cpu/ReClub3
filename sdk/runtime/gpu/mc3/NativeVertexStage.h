#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "gpu/backend_common.h"

namespace gpu {

// The queue owns an immutable program snapshot for diagnostics on a bank miss.
// The source shader can be deleted or replaced immediately after submission.
struct NativeVertexStage {
    std::uint64_t key = 0;
    // key keeps the reference identity. layoutKey ignores placement of a
    // declaration-only object so a different allocation can use the same code.
    std::uint64_t layoutKey = 0;
    FixedKey fk{};
    std::shared_ptr<const std::vector<std::uint32_t>> program;
    bool valid = false;
    bool prog = false;
    bool quad = false;
    bool fixed_transform = false;
    bool sprite = false;
    bool viewportOffset = false;
};

namespace native_vertex_detail {

using Words = std::vector<std::uint32_t>;

struct Program {
    std::shared_ptr<const Words> words;
    std::uint64_t hash = 0;
    bool viewportOffset = false;
};

// Only the producer inspects the original words. No shader object, handle or
// mutable VertexShader::hash survives here. Compare complete programs including
// the last instruction and any trailing words, as the legacy key does.
inline Program Snapshot(const Words& original) {
    constexpr std::size_t kSlots = 16;
    constexpr std::size_t kCachedWords = 136 * 4;  // XDK program slots, four words per instruction
    struct Cache {
        std::array<Program, kSlots> entries{};
        std::size_t last = 0;
        std::size_t next = 0;
    };
    static thread_local Cache cache;
    auto matches = [&](const Program& entry) { return entry.words && *entry.words == original; };
    if (matches(cache.entries[cache.last])) return cache.entries[cache.last];
    for (std::size_t i = 0; i != kSlots; ++i) {
        if (i == cache.last || !matches(cache.entries[i])) continue;
        cache.last = i;
        return cache.entries[i];
    }

    auto words = std::make_shared<const Words>(original);
    Program snapshot{words, Hash(words->data(), words->size() * sizeof(std::uint32_t)) | 1,
                     ReadsViewportOffset(*words)};
    // Oversized programs still get an independent snapshot. Never retain one
    // in the bounded producer cache after the draw leaves the queue.
    if (words->size() <= kCachedWords) {
        cache.entries[cache.next] = snapshot;
        cache.last = cache.next;
        cache.next = (cache.next + 1) % kSlots;
    }
    return snapshot;
}

// The declaration contributes a register mask, a decoder and a fixed key.
// Normalise the object address to its tag (1). Leave the FVF bits intact.
inline std::uint64_t FixedLayoutKey(std::uint32_t handle, std::uint16_t regs, std::uint64_t decode,
                                    bool pretransformed, bool quad, const FixedKey& fixed) {
    constexpr std::uint64_t declarationSalt = 0x10000, pretransformedSalt = 0x5A5A;
    constexpr std::uint64_t quadSalt = 0xC3C30000;
    auto key = Hash(&handle, sizeof(handle), regs | declarationSalt);
    key = Hash(&decode, sizeof(decode), key);
    if (pretransformed) key ^= pretransformedSalt;
    if (quad) key ^= quadSalt;
    return Hash(&fixed, sizeof(fixed), key);
}

}  // namespace native_vertex_detail

// The legacy backend provides the raw vertex key before the bank lookup.
inline std::uint64_t NativeVertexLayoutKey(std::uint32_t handle, const Assembled& a, const DrawShaders& sh) {
    if (sh.prog || !(handle & 1u)) return sh.vkey;
    return native_vertex_detail::FixedLayoutKey(1, a.regs, a.decode, a.pretransformed, sh.quad, sh.fk);
}

// Submit only meshes already accepted by CaptureNativeMesh. Assembly keeps
// the register mask and converts every attribute to float4 on the CPU path.
inline NativeVertexStage CaptureNativeVertexStage(const State& state, const NativeMesh& mesh) {
    NativeVertexStage stage;
    if (!mesh.regs || !mesh.count) return stage;
    const bool points = mesh.primitive == MeshPrimitive::Points;
    stage.prog = (state.vs_handle & 1u) && state.vs && !state.vs->program.empty();
    stage.quad = mesh.count <= kQuadVertices && !state.rs[kRsZEnable] && !points;
    stage.fixed_transform = !stage.prog && !mesh.pretransformed;
    stage.sprite = stage.prog && points && state.rs[kRsPointSpriteEnable];

    const std::uint64_t decode = mesh.convert ? 0 : mesh.decode;
    if (stage.prog) {
        constexpr std::uint64_t quadSalt = 0xC3C30000, spriteSalt = 0x3C3C0000;
        auto program = native_vertex_detail::Snapshot(state.vs->program);
        stage.key = Hash(&decode, sizeof(decode), program.hash ^ mesh.regs);
        if (stage.quad) stage.key ^= quadSalt;
        if (stage.sprite) stage.key ^= spriteSalt;
        stage.layoutKey = stage.key;
        stage.viewportOffset = program.viewportOffset;
        stage.program = std::move(program.words);
    } else {
        stage.viewportOffset = true;
        stage.fk = MakeFixedKey(state);
        const auto keyFor = [&](std::uint32_t handle) {
            return native_vertex_detail::FixedLayoutKey(handle, mesh.regs, decode, mesh.pretransformed,
                                                        stage.quad, stage.fk);
        };
        stage.key = keyFor(state.vs_handle);
        stage.layoutKey = state.vs_handle & 1u ? keyFor(1) : stage.key;
    }
    stage.valid = true;
    return stage;
}

// Also available before queue submission for the draw constants.
inline DrawShaders ResolveNativeVertexStage(const NativeVertexStage& stage) noexcept {
    DrawShaders shaders;
    shaders.prog = stage.prog;
    shaders.quad = stage.quad;
    shaders.fixed_transform = stage.fixed_transform;
    shaders.sprite = stage.sprite;
    shaders.fk = stage.fk;
    shaders.vkey = stage.key;
    return shaders;
}

// Diagnostic equivalent of VertexHlsl. The caller applies ReversedDepthHlsl
// and, for quads, QuadHlsl in the same order as the reference backend.
inline std::string NativeVertexHlsl(const NativeVertexStage& stage, const Assembled& a,
                                    const DrawShaders& shaders) {
    if (!stage.valid) return {};
    if (!shaders.prog) return FixedVertexHlsl(a.regs, a.pretransformed, a.decode, shaders.fk);
    if (!stage.program) return {};
    auto source = VertexProgramHlsl(*stage.program, a.regs, a.decode);
    if (shaders.sprite) {
        constexpr char coord[] = "    o.tc3 = oT3;\n";
        const auto at = source.find(coord);
        if (at != std::string::npos) source.replace(at, sizeof(coord) - 1, "    o.tc3 = oPts;\n");
    }
    return source;
}

}  // namespace gpu
