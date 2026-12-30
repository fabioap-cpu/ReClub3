// MC3 fixed-strip host entry points. Include once in d3d8.cpp after
// DispatchInlineVertices and before SubmitInlineBlock.

// Called under the producer lock. A fixed call falling through to the
// original writer is counted both as a declined hook and a legacy block.
// Blocks with no hook at all (for instance an old DLL) therefore stand out.
namespace mc3_rectangles {
enum class Reason : size_t { Reference, Busy, Pending, Caller, Range, Layout, Alias, Count };
struct Audit {
    std::array<uint64_t, gpu::mc3pc::kInlineSites.size()> calls{}, direct{}, legacy{};
    std::array<uint64_t, size_t(Reason::Count)> reasons{};
    uint64_t otherLegacy = 0;
    std::ofstream out;
} audit;

void Legacy(gpu::mc3pc::InlineReservation reservation) {
    if (reservation.site < audit.legacy.size()) ++audit.legacy[reservation.site];
    else ++audit.otherLegacy;
}

void EndFrame() {
    using gpu::mc3pc::kInlineSites;
    const auto frame = g_commands.frame;
    if (g_commands.dir.empty() || (frame != 1 && frame % 120)) return;
    auto& out = audit.out;
    if (!out.is_open()) {
        out.open(g_commands.dir / "rectangles.tsv");
        if (!out.is_open()) return;
        out << "frame\tcalls\tdirect\tdelegated\tlegacy_fixed\tdynamic_direct\tlegacy_dynamic"
               "\tlegacy_other\tinline_total\tinline_remaining\treference\tbusy\tpending"
               "\tcaller\trange\tlayout\talias";
        for (const auto& site : kInlineSites) if (site.vertexWords)
            out << std::hex << "\tcalls_" << site.beginReturn << "\tdirect_" << site.beginReturn
                << "\tlegacy_" << site.beginReturn;
        out << std::dec << '\n';
    }
    uint64_t calls = 0, direct = 0, legacy = 0, dynamic = 0;
    for (size_t i = 0; i != kInlineSites.size(); ++i) {
        if (kInlineSites[i].vertexWords) {
            calls += audit.calls[i];
            direct += audit.direct[i];
            legacy += audit.legacy[i];
        } else dynamic += audit.legacy[i];
    }
    const auto remaining = int64_t(g_commands.inlineCalls) - int64_t(direct) - int64_t(g_writerAudit.direct);
    out << frame << '\t' << calls << '\t' << direct << '\t' << calls - direct
        << '\t' << legacy << '\t' << g_writerAudit.direct << '\t' << dynamic
        << '\t' << audit.otherLegacy << '\t' << g_commands.inlineCalls << '\t' << remaining;
    for (auto n : audit.reasons) out << '\t' << n;
    for (size_t i = 0; i != kInlineSites.size(); ++i) if (kInlineSites[i].vertexWords)
        out << '\t' << audit.calls[i] << '\t' << audit.direct[i] << '\t' << audit.legacy[i];
    out << std::endl;
}
} // namespace mc3_rectangles

namespace mc3_rectangles {
// XYZRHW and UVs are raw float32 bit patterns. The game copies them verbatim,
// even when one corner contains negative zero, a denormal or a NaN.
struct TextureRect {
    uint32_t u0, v0, u1, v1;
};
struct Rectangle {
    uint32_t left, top, right, bottom, z, rhw, diffuse;
    TextureRect uv, light{};
};

// All three declarations use the same strip order. No console command,
// method count or word pattern is examined to choose a vertex format.
void SubmitRectangle(const Rectangle& r, uint32_t stride, uint8_t* vertices) {
    for (unsigned i = 0; i != 4; ++i) {
        const bool right = i & 2, bottom = i & 1;
        std::array<uint32_t, 10> vertex{
            right ? r.right : r.left, bottom ? r.bottom : r.top, r.z, r.rhw};
        unsigned next = 4;
        if (stride != 24) {
            vertex[next++] = r.diffuse;
            vertex[next++] = 0xffffffffu;
        }
        vertex[next++] = right ? r.uv.u1 : r.uv.u0;
        vertex[next++] = bottom ? r.uv.v1 : r.uv.v0;
        if (stride == 40) {
            vertex[next++] = right ? r.light.u1 : r.light.u0;
            vertex[next++] = bottom ? r.light.v1 : r.light.v0;
        }
        std::memcpy(vertices + i * stride, vertex.data(), stride);
    }
    const gpu::mc3pc::NativeInline draw{gpu::MeshPrimitive::TriangleStrip, vertices, 4, stride};
    if (g_commands.enabled) {
        ++g_commands.inlineCalls;
        g_inlineAudit.Record(gpu::mc3pc::InlineRoute::Direct, g_inlineReservation, draw);
    }
    DispatchInlineVertices(draw);
}

// Only the boundary between the two adjacent XDK calls is under study.
// The original caller has already transformed coordinates and pushed the
// size. Stack slots count from the ESP after the original BeginPush returns.
template<class FlagState>
bool TryFixedRange(X86Context& ctx, uint32_t beginReturn, FlagState& flags) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    using namespace gpu::mc3pc;
    auto reject = [](Reason reason) {
        if (g_commands.enabled) ++audit.reasons[size_t(reason)];
        return false;
    };
    auto reservation = BeginInline(beginReturn, 0);
    if (reservation.site >= kInlineSites.size()) return reject(Reason::Caller);
    const auto& site = kInlineSites[reservation.site];
    // Exactly four vertices, so bytes/vertex equals DWORDs/strip.
    const auto stride = site.vertexWords;
    if (!stride) return reject(Reason::Caller);
    if (g_commands.enabled) ++audit.calls[reservation.site];
    if (g_inlineReference) return reject(Reason::Reference);
    if (!g_scratch_push || g_scratch_size < 0x10000 || g_writer.begin || g_push_begin)
        return reject(Reason::Busy);
    if (g_walk != Dev(kDevPush)) return reject(Reason::Pending);
    if (ctx.esp < 4 || uint64_t(ctx.esp) + 108 > UINT32_MAX) return reject(Reason::Range);
    reservation.words = R32(ctx.esp);
    if (reservation.words != stride + 5) return reject(Reason::Range);
    if (VertexBytes() != stride) return reject(Reason::Layout);
    const uint32_t sp = ctx.esp + 4;
    const uint32_t end = g_scratch_push + 20 + 4 * stride;
    if (sp - 8 < end && sp + 104 > g_scratch_push) return reject(Reason::Alias);
    const auto s = [sp](unsigned slot) { return R32(sp + 4 * slot); };
    Rectangle r{};
    switch (beginReturn) {
        case 0x00041504:
            r = {s(4), s(9), s(6), s(5), s(10), s(11), 0, {s(12), s(13), s(14), s(8)}};
            ctx.ebx = r.right; ctx.ecx = r.uv.v1; ctx.edx = r.rhw;
            ctx.esi = r.bottom; ctx.edi = r.uv.u1; ctx.ebp = r.uv.v0;
            break;
        case 0x00041d72:
            r = {s(8), s(14), s(15), s(16), s(9), s(10), s(25),
                 {s(11), s(12), s(17), s(21)}, {s(11), s(12), s(22), s(18)}};
            ctx.ebx = r.bottom; ctx.ecx = r.light.v1; ctx.edx = r.uv.u1;
            ctx.esi = r.diffuse; ctx.edi = r.light.u1; ctx.ebp = r.uv.v1;
            break;
        case 0x000e3933:
        case 0x00332969:
            r = {s(6), s(7), s(8), s(11), s(13), s(14), s(19), {s(10), s(15), s(16), s(12)}};
            ctx.ebx = r.uv.u1; ctx.ecx = r.uv.v1; ctx.edx = r.rhw;
            ctx.esi = r.diffuse; ctx.edi = r.bottom; ctx.ebp = r.uv.v0;
            break;
        case 0x002d1a2f:
            r = {s(11), s(6), s(7), s(8), ctx.ebx, ctx.ebp, ctx.edi, {s(18), s(12), s(13), s(9)}};
            ctx.ecx = r.uv.v1; ctx.edx = r.bottom;
            break;
        case 0x002d1c51:
            r = {s(6), s(7), s(8), s(11), s(13), s(21), s(18), {s(10), s(14), s(15), s(12)}};
            ctx.ebx = r.uv.u1; ctx.ecx = r.z; ctx.edx = r.uv.v1;
            ctx.esi = 0; ctx.edi = r.bottom; ctx.ebp = r.uv.v0;
            break;
        case 0x002d1e06:
            r = {s(4), s(5), s(7), s(10), s(12), s(6), s(17), {s(9), s(13), s(14), s(11)}};
            ctx.ebx = r.uv.u1; ctx.ecx = r.uv.v1; ctx.edx = r.rhw;
            ctx.esi = 0; ctx.edi = r.bottom; ctx.ebp = r.uv.v0;
            break;
        case 0x002d20be:
            r = {s(22), s(8), s(10), s(11), ctx.ebx, s(15), ctx.ebp, {s(20), s(9), s(12), s(13)}};
            ctx.ecx = r.uv.u1; ctx.edx = r.uv.v1;
            break;
        default: return reject(Reason::Caller);
    }

    // The scratch allocation cannot grow here. Preserve the payload at its
    // old address, the two final stack words, GP values and local flags.
    if (g_commands.enabled) ++audit.direct[reservation.site];
    g_inlineReservation = reservation;
    g_push_begin = ScratchPush((stride + 6) * 4);
    W32(sp - 4, end);
    W32(sp - 8, site.endReturn);
    SubmitRectangle(r, stride, static_cast<uint8_t*>(HostPtr(g_push_begin + 12)));
    g_push_begin = 0;
    ScratchPush();
    ctx.eax = end;
    ctx.esp = sp;
    const uint32_t before = end - 8;
    flags.cf = end < before;
    flags.of = ((before ^ end) & (8u ^ end)) >> 31;
    flags.zf = end == 0;
    flags.sf = end >> 31;
    flags.pf = X86_PARITY(end);
    return true;
}
} // namespace mc3_rectangles

// Optional [[hook]] host side for the existing SDK. The call site is a
// compile-time constant. No return-address sniffing or instruction patches.
bool Mc3Rectangle00041504(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x00041504, ctx);
}
bool Mc3Rectangle00041D72(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x00041D72, ctx);
}
bool Mc3Rectangle000E3933(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x000E3933, ctx);
}
bool Mc3Rectangle002D1A2F(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x002D1A2F, ctx);
}
bool Mc3Rectangle002D1C51(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x002D1C51, ctx);
}
bool Mc3Rectangle002D1E06(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x002D1E06, ctx);
}
bool Mc3Rectangle002D20BE(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x002D20BE, ctx);
}
bool Mc3Rectangle00332969(X86Context& ctx, uint8_t*) {
    return mc3_rectangles::TryFixedRange(ctx, 0x00332969, ctx);
}
