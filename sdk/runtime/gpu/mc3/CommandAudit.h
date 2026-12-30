#pragma once
#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <tuple>

namespace gpu::mc3pc {

// Producer-only counters. All recording happens with the device lock held.
// Limit detailed state traces to the first occurrence of a distinct draw site/layout.
struct CommandAudit {
    const bool enabled = [] {
        const auto* value = std::getenv("MC3_RENDER_AUDIT");
        return value && value[0] == '1' && !value[1];
    }();
    struct Binding { uint32_t site{}, handle{}; };
    Binding vertex, streams[2];
    uint64_t frame{}, walks{}, headers{}, submissions{}, skipped{}, invalid{}, inlineCalls{};
    std::array<uint64_t, 0x800> methods{};
    std::map<uint32_t, uint64_t> callers;
    std::set<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t, uint32_t>> recorded;
    std::ofstream out, details;
    std::filesystem::path dir;

    void Point(uint32_t method) {
        if (method / 4 < methods.size()) ++methods[method / 4];
    }
    void Open() {
        if (out.is_open()) return;
        dir = app::ExeDir() / "render-audit";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec) return;
        out.open(dir / "commands.tsv");
        details.open(dir / "layout.tsv");
        out << "frame\tpending_ranges\theaders\tpushed\tindexed\tunbound\tmalformed\n";
        details << "frame\tsite\tprim\tcount\tindices\tvb0\tstride0\tvb1\tstride1\tcachedVS\tsetVS\tvalue"
                   "\tset0\thandle0\tset1\thandle1\tstack\n";
    }
    template<typename ReadWord>
    void Indexed(const State& state, uint32_t sp, uint32_t prim, uint32_t count,
                 uint32_t indices, ReadWord read) {
        const auto site = read(sp);
        ++submissions;
        ++callers[site];
        if (state.vs_handle != 0) return;
        ++skipped;
        const auto& a = state.streams[0];
        const auto& b = state.streams[1];
        if (recorded.size() >= 256 ||
            !recorded.emplace(site, prim, count, a.stride, b.stride).second) return;
        Open();
        details << std::dec << frame << '\t' << std::hex << site << '\t' << std::dec << prim << '\t'
                << count << '\t' << std::hex << indices << '\t' << a.vb << '\t' << std::dec << a.stride
                << '\t' << std::hex << b.vb << '\t' << std::dec << b.stride << '\t' << std::hex
                << read(0x5594A0) << '\t' << vertex.site << '\t' << vertex.handle;
        for (auto v : streams) details << '\t' << v.site << '\t' << v.handle;
        details << '\t';
        // Never read beyond the stack page or follow a title pointer.
        for (unsigned i = 4; i < 13 && (sp & 4095u) + i * 4 + 4 <= 4096; ++i)
            details << read(sp + i * 4) << ' ';
        details << std::endl;
    }
    void EndFrame() {
        if (++frame % 120 != 0 && frame != 1) return;
        Open();
        if (!out.is_open()) return;
        out << frame << '\t' << walks << '\t' << headers << '\t' << inlineCalls << '\t'
            << submissions << '\t' << skipped << '\t' << invalid << std::endl;
        std::ofstream list(dir / "methods.tsv");
        list << "kind\thex\tcount\n";
        for (size_t i = 0; i < methods.size(); ++i)
            if (methods[i]) list << "method\t" << std::hex << 4 * i << '\t' << std::dec << methods[i] << '\n';
        for (auto [addr, n] : callers)
            list << "indexed\t" << std::hex << addr << '\t' << std::dec << n << '\n';
    }
};
}  // namespace gpu::mc3pc
