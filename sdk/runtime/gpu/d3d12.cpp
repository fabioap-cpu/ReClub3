#include "app/mc3.h"
// The title's Direct3D 8 calls drawn with Direct3D 12
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <bit>
#include <unordered_map>
#include <unordered_set>

#include <imgui.h>
#include <backends/imgui_impl_dx12.h>
#include <backends/imgui_impl_win32.h>

#include "app/app.h"
#include "core/diag.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "gpu/backend_common.h"
#include "gpu/mc3/NativeTexture.h"
#include <optional>
#include "gpu/ext.h"
#include "gpu/shaders.h"
#include "gpu/texture.h"
#include "gpu/texturedumper.h"
#include "gpu/vertex.h"
#include "gpu/mc3/RenderAudit.h"
#include "gpu/mc3/NativeDraw.h"
#include "gpu/mc3/NativeTransfer.h"
#include <type_traits>
#ifdef MC3_NATIVE_SHADERS
#include "gpu/mc3/NativeShaders.h"
#include "gpu/mc3/NativeLayerShaders.h"
#include "gpu/mc3/remaster/Materials.h"
#include "gpu/mc3/remaster/CitySurface.h"
#include "gpu/mc3/remaster/StreetFinishes.h"
#include "gpu/mc3/remaster/SceneProjection.h"
#include "gpu/mc3/remaster/SceneBoundary.h"
#include "gpu/mc3/remaster/LightGrid.h"
#include "gpu/mc3/remaster/SolarLighting.h"
#include "gpu/mc3/remaster/Weather.h"
#include "gpu/mc3/remaster/HudAtlas.h"
#include "gpu/mc3/remaster/FacadeLayout.h"
#include "gpu/mc3/remaster/Gps.h"
#include "gpu/mc3/remaster/MotionHistory.h"
#include "gpu/mc3/remaster/WorldLamps.h"
#include "gpu/mc3/remaster/MapStreetLamps.h"
#include "gpu/mc3/remaster/ShadowGeometry.h"
#include "gpu/mc3/remaster/FacadeReflections.h"
#include "gpu/mc3/remaster/GrassGeometry.h"
#include "mc3_lighting.inc"
#endif
#include "kernel/kernel.h"

using Microsoft::WRL::ComPtr;

namespace gpu {

namespace {

// The validation frontend and the typed queue use one command recorder.
template <class Input>
inline constexpr bool kPacket = std::is_same_v<Input, NativeDrawPacket>;

constexpr int kFrames = 3;
constexpr uint64_t kStaleFrames = 8;  // frames a target may go unused and still be read back
constexpr uint64_t kUploadSize = 64ull << 20;
// a draw starting with less than this left in the frame's ring waits for the GPU and starts the ring over
constexpr uint64_t kUploadReserve = 8ull << 20;
constexpr uint32_t kSrvCount = 3 * 32768;
constexpr uint32_t kSamplerCount = 2048;
constexpr uint32_t kRtvCount = 1024;
constexpr uint32_t kDsvCount = 256;
constexpr uint32_t kQueries = 8192;  // occlusion queries in flight, several frames of counted draws
constexpr uint32_t kNoQuery = ~0u;

D3D12_BLEND Blend(uint32_t v, bool alpha) {
    switch (v) {
        case 0: return D3D12_BLEND_ZERO;
        case 1: return D3D12_BLEND_ONE;
        case 0x300: return alpha ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_SRC_COLOR;
        case 0x301: return alpha ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_INV_SRC_COLOR;
        case 0x302: return D3D12_BLEND_SRC_ALPHA;
        case 0x303: return D3D12_BLEND_INV_SRC_ALPHA;
        case 0x304: return D3D12_BLEND_DEST_ALPHA;
        case 0x305: return D3D12_BLEND_INV_DEST_ALPHA;
        case kBlendDestColor: return alpha ? D3D12_BLEND_DEST_ALPHA : D3D12_BLEND_DEST_COLOR;
        case 0x307: return alpha ? D3D12_BLEND_INV_DEST_ALPHA : D3D12_BLEND_INV_DEST_COLOR;
        case 0x308: return D3D12_BLEND_SRC_ALPHA_SAT;
        case 0x8001: case 0x8003: return D3D12_BLEND_BLEND_FACTOR;
        case 0x8002: case 0x8004: return D3D12_BLEND_INV_BLEND_FACTOR;
        default: return D3D12_BLEND_ONE;
    }
}

// D3DBLENDOP, GL values
D3D12_BLEND_OP BlendOp(uint32_t v) {
    switch (v) {
        case 0x800A: return D3D12_BLEND_OP_SUBTRACT;
        case 0xF005:  // NV097 reverse subtract signed (shadow volumes)
        case 0x800B: return D3D12_BLEND_OP_REV_SUBTRACT;
        case 0xF006: return D3D12_BLEND_OP_ADD;  // NV097 add signed
        case 0x8007: return D3D12_BLEND_OP_MIN;
        case 0x8008: return D3D12_BLEND_OP_MAX;
        default: return D3D12_BLEND_OP_ADD;
    }
}

D3D12_COMPARISON_FUNC Cmp(uint32_t v) { return D3D12_COMPARISON_FUNC(CmpFunc(v)); }

// D3DSTENCILOP, GL values
D3D12_STENCIL_OP StencilOp(uint32_t v) {
    switch (v) {
        case 0: return D3D12_STENCIL_OP_ZERO;
        case 0x1E01: return D3D12_STENCIL_OP_REPLACE;
        case 0x1E02: return D3D12_STENCIL_OP_INCR_SAT;
        case 0x1E03: return D3D12_STENCIL_OP_DECR_SAT;
        case 0x150A: return D3D12_STENCIL_OP_INVERT;
        case 0x8507: return D3D12_STENCIL_OP_INCR;
        case 0x8508: return D3D12_STENCIL_OP_DECR;
        default: return D3D12_STENCIL_OP_KEEP;
    }
}

// D3DTADDRESS: 1 wrap, 2 mirror, 3 clamp, 4 border, 5 clamp to edge
D3D12_TEXTURE_ADDRESS_MODE Address(uint32_t v) {
    switch (v) {
        case 2: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
        case 3: case 5: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        case 4: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
        default: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    }
}

// rows of a texture upload start D3D12_TEXTURE_DATA_PITCH_ALIGNMENT apart
uint32_t UploadPitch(uint32_t row_bytes) { return (row_bytes + 255) & ~255u; }

D3D12_RESOURCE_DESC BufferDesc(uint64_t bytes) {
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = bytes;
    bd.Height = 1;
    bd.DepthOrArraySize = 1;
    bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return bd;
}

// one level, one sample: callers set Flags where they differ
D3D12_RESOURCE_DESC Texture2DDesc(DXGI_FORMAT fmt, uint64_t w, uint32_t h) {
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    return td;
}

struct Tex {
    ComPtr<ID3D12Resource> res;
    TextureDesc d;
    DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN;
    uint32_t levels = 1;
    uint64_t sig = 0;
    uint64_t materialImage = 0;
    bool materialImageValid = false;
    uint64_t hudIndices = 0;
    uint64_t frame = 0;
    NativeTextureWrites writes;
    uint32_t bytes = 0;
    uint64_t palette = 0;  // hash of the colours a P8 texture was decoded with
    uint8_t flags = 0;  // Extension::Decoded's
    const Tex* swap = nullptr;  // the texture pack's image drawn in its place
    uint64_t pack_key = 0;      // its pack image is still loading
    uint32_t pack_gen = 0;      // texturedumper::Generation the key was taken at, 0 after new bytes
};

// Shrink's settings past the source and the size
struct ShrinkOptions {
    uint32_t taps = 1;
    // into: a copy from an earlier call to draw over again, in state into_state
    ID3D12Resource* into = nullptr;
    D3D12_RESOURCE_STATES into_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
    float mul = 1;
};

// a draw's four texture stages: BindStageTexturesAndTargets fills them, the constants, views and samplers read them
struct DrawTextures : StageInfo {
    NativeTextureBindings images;
    uint64_t materialImages[4]{};
    uint64_t hudIndices{};
    bool hudOverride{};
    D3D12_SHADER_RESOURCE_VIEW_DESC sv[4];
    ID3D12Resource* res[4];
};

// what the last draw set on the command list, so the next one sets only what differs; anything else that sets them
// clears it
struct DrawBinds {
    ID3D12PipelineState* pso = nullptr;
    D3D_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
    bool rasterizer = false;  // viewport and scissor hold
    D3D12_VIEWPORT viewport{};
    D3D12_RECT scissor{};
    bool output = false;  // blend and stencil hold
    float blend[4] = {};
    uint32_t stencil = 0;
    D3D12_GPU_VIRTUAL_ADDRESS vsc = 0;  // root constant buffers
    D3D12_GPU_VIRTUAL_ADDRESS dc = 0;
    uint32_t views = UINT32_MAX;  // root descriptor table slots
    uint32_t samplers = UINT32_MAX;
};

class D3D12Backend final : public Backend, public Context {
public:
    ~D3D12Backend() override;
    bool Init(uint32_t width, uint32_t height) override;
    void Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z,
               uint32_t stencil) override;
    void Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) override;
    bool WantsDrawPackets() const override {
        return !ext_ && !audit_.reference && (audit_.screen || !g_capture.load(std::memory_order_relaxed));
    }
    void BeginPacketFrame(bool enabled) override;
    void VerifyDraw(const NativeDrawPacket&, const Assembled&, const DrawTextures&, const DrawShaders&,
                    const VertexConstants&, const PixelKey&, const PsoKey&, const DrawConstants&, GuestExtent, uint32_t);
    void DrawPacket(const NativeDrawPacket&, const VertexConstants&, const NativeMesh&, const uint8_t*) override;
    void ClearPacket(const NativeClearPacket&, uint32_t count, const uint8_t* rects, uint32_t flags,
                     uint32_t color, float z, uint32_t stencil) override;
    bool AcceptsNativeMeshes() const override { return !ext_ && !audit_.reference; }
    void DrawMesh(const State& s, const NativeMesh& mesh, const uint8_t* indices) override;
    template <class Input>
    void DrawImpl(const Input& s, const VertexConstants& constants, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices,
                  const NativeMesh* mesh);
    void Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects, uint32_t dst_points,
              float src_kx, float src_ky) override;
    void Present(const Surface& front) override;
    bool WantsTransferPackets() const override { return true; }
    void CopyPacket(const NativeCopyPacket& copy) override;
    void PresentPacket(const NativeSurfaceView& front) override;
    void CopyImages(const NativeCopyPacket& copy);
    void PresentSurface(const NativeSurfaceView& front);
    void WaitGpuFrame(uint64_t n) override;
    void Sync(uint32_t data, uint32_t size) override;
    void SyncLate(uint32_t data) override;
    bool DeliverLate(uint32_t data) override;
    void RecordLate(uint32_t data) override;
    void Flush() override;
    void SetGamma(const uint8_t* ramp) override;
    void ClearReport() override { counted_.clear(); }
    // done once the list being recorded, the next fence value, has run
    void GetReport(uint32_t report) override { reports_.push_back({report, counted_, fence_value_ + 1}); }
    bool Lost() override { return dev_ && FAILED(dev_->GetDeviceRemovedReason()); }

    ID3D12Device* Device() override { return dev_.Get(); }
    ID3D12GraphicsCommandList* List() override { return cl_.Get(); }
    void Release(ComPtr<ID3D12Resource> r) override { CurrentFrame().garbage.push_back(std::move(r)); }
    D3D12_CPU_DESCRIPTOR_HANDLE View(const Target& t) override { return Cpu(rtv_heap_.Get(), t.view, rtv_inc_); }
    void Unbind() override { bound_rt_ = bound_ds_ = nullptr; }
    void Capture(Target& t, const char* tag, float mul) override;
    float Scale() const override { return scale_; }
    void GuestSize(uint32_t& w, uint32_t& h) const override {
        w = guest_w_;
        h = guest_h_;
    }
    uint64_t Presents() const override { return presents_; }

private:
    struct Frame {
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12Resource> upload;
        uint8_t* map = nullptr;
        uint64_t used = 0;
        uint64_t fence = 0;
        std::vector<ComPtr<ID3D12Resource>> garbage;
        uint32_t srv = 0;
    };
    struct Alloc {
        ID3D12Resource* res;
        uint64_t off;
        uint8_t* cpu;
        D3D12_GPU_VIRTUAL_ADDRESS gpu;
    };

    Alloc Upload(uint64_t size, uint64_t align = 256);
    D3D12_GPU_VIRTUAL_ADDRESS UploadSmallGeometry(const void* data, uint32_t size);
    struct SmallGeometry {
        D3D12_GPU_VIRTUAL_ADDRESS gpu{};
        uint32_t bytes{};
        std::array<uint8_t,512> copy;
    };
    std::array<SmallGeometry,64> smallGeometry_{};
    uint64_t reusedGeometryBytes_ = 0;
    Frame& CurrentFrame() { return frames_[frame_ % kFrames]; }
    uint32_t AllocSrvSlots(uint32_t n);
    D3D12_CPU_DESCRIPTOR_HANDLE Cpu(ID3D12DescriptorHeap* h, uint32_t i, uint32_t inc) {
        auto c = h->GetCPUDescriptorHandleForHeapStart();
        c.ptr += size_t(i) * inc;
        return c;
    }
    D3D12_GPU_DESCRIPTOR_HANDLE Gpu(ID3D12DescriptorHeap* h, uint32_t i, uint32_t inc) {
        auto g = h->GetGPUDescriptorHandleForHeapStart();
        g.ptr += uint64_t(i) * inc;
        return g;
    }
    void Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES& cur, D3D12_RESOURCE_STATES want) override;
    void Begin();
    void Submit(bool wait);
    void WaitFence(uint64_t value);
    void SetFullViewport(uint32_t w, uint32_t h);
    void SetBlitTarget(D3D12_CPU_DESCRIPTOR_HANDLE rtv, uint32_t w, uint32_t h);
    void Blit(ID3D12Resource* src, DXGI_FORMAT fmt, const float uvrect[4], bool gamma, bool alpha, uint32_t taps = 1,
              float mul = 1, DXGI_FORMAT rtv = kBgra) override {
        Blit(src, fmt, uvrect, BlitOptions{.gamma = gamma, .alpha = alpha, .taps = taps, .mul = mul, .rtv = rtv});
    }
    void Blit(ID3D12Resource* src, DXGI_FORMAT fmt, const float uvrect[4], const BlitOptions& o);
    uint32_t EnsureBlitSamplers();
    void DrawFullScreen(ID3D12PipelineState* pso, D3D12_GPU_VIRTUAL_ADDRESS cb, uint32_t srv_slot,
                        std::optional<uint32_t> sampler_slot = {});
    ID3D12Resource* Feedback(Target& t) override;
    void Resolve(Target& t) {
        if (t.range != 1 && ext_) ext_->Resolve(*this, t);
    }
    // Pass, then its step
    void Pass(const char* hlsl, const char* entry, DXGI_FORMAT rtv, D3D12_CPU_DESCRIPTOR_HANDLE rh, uint32_t w,
              uint32_t h, ID3D12Resource* const src[3], const DXGI_FORMAT fmt[3], const float p[8],
              float blend) override;
    ID3D12PipelineState* EnsurePassPipeline(const char* hlsl, const char* entry, DXGI_FORMAT rtv, float blend);
    // Draw, in call order, each callee right after its caller
    template <class Input>
    bool DepthCopy(const Input& s, NativeTextureBindings& images);
    ID3D12PipelineState* EnsureDepthCopyPipeline();
    void DrawDepthCopy(Target& src, Target& dst, ID3D12PipelineState* pso);
    template <class Input>
    bool AssembleDraw(const Input& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices,
                      Assembled& a, const NativeMesh* mesh);
    template <class Input>
    bool BindTargets(const Input& s);
    template <class Input>
    void EnsureVertexShader(const Input& s, const Assembled& a, DrawShaders& sh);
    template <class Input>
    bool BindStageTexturesAndTargets(const Input& s, DrawTextures& stages);
    template <class Input>
    ID3D12Resource* BindTexture(const Input& s, int stage, DrawTextures& stages);
    template <class Input>
    ID3D12Resource* BindTargetTexture(const Input& s, int stage, const TextureDesc& d, Target& t, bool box,
                                      DrawTextures& stages);
    ID3D12Resource* BindGuestTexture(const StagePalette* palette, int stage, const TextureDesc& d, const FormatInfo& fi,
                                     DrawTextures& stages);
    bool CreateTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, uint64_t key);
    void UploadTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, const uint8_t* p, const uint32_t* colours,
                       bool same);
    void UploadTextureLevel(Tex& tx, uint32_t f, uint32_t l, std::span<const uint8_t> px, uint32_t pitch);
    void LatchPackKey(Tex& tx, const TextureDesc& d, const FormatInfo& fi, const uint32_t* colours);
    void LatchPackImage(Tex& tx);
    void CreatePackTexture(Tex& r, const texturedumper::Image& img);
    void ReleasePackTextures();
    void EnsurePixelShader(const PixelKey& pk, DrawShaders& sh);
    template <class Input>
    void BuildPipelineKey(const Input& s, const Assembled& a, uint64_t vh, uint64_t ph, PsoKey& k);
    ID3D12PipelineState* EnsurePipeline(const PsoKey& k, ID3DBlob* vs, ID3DBlob* ps, bool writeSurface = false);
    void FillPipelineDesc(const PsoKey& k, ID3DBlob* vs, ID3DBlob* ps, D3D12_GRAPHICS_PIPELINE_STATE_DESC& d) const;
    void ExpandPoints(D3D12_GRAPHICS_PIPELINE_STATE_DESC& d, bool sprite);
    float TargetScale() const;  // host pixels per console pixel of the bound target
    uint8_t* UploadVertexConstants(const VertexConstants& constants);
    template <class Input>
    void UploadConstants(const Input& s, const VertexConstants& constants, const DrawShaders& sh, const PsoKey& k, const DrawTextures& stages,
                         GuestExtent size, DrawConstants& c);
    void CaptureTextures(const State& s, const DrawTextures& stages);
    template <class Input>
    void SetTextureViewsAndSamplers(const Input& s, const Assembled& a, DrawTextures& stages);
    uint32_t EnsureViewSet(const DrawTextures& stages);
    template <class Input>
    uint32_t EnsureStageSamplers(const Input& s, const DrawTextures& stages, bool clamp, bool fixed);
    template <class Input>
    void SetViewportScissor(const Input& s, uint32_t gw);
    template <class Input>
    void SetBlendFactorStencilRef(const Input& s);
    void UpdateTargetUsed(uint32_t data);
    void DrawGeometry(const Assembled& a, const DrawShaders& sh, const PsoKey& k,
                      const VertexConstants& vc, const DrawConstants& dc, uint64_t skip);
    void IssueGeometry(const Assembled& a, uint64_t skip = 0);
    void UploadVertexBuffers(const Assembled& a, D3D12_VERTEX_BUFFER_VIEW* vbv);
    // visibility tests
    bool EnsureQueries();
    uint32_t BeginCountedDraw(bool enabled);
    void EndCountedDraw(uint32_t query);
    float SamplesPerPixel() const;
    void DeliverReports();
    // shaders by source hash: Compile returns the bytecode and sets hash
    ID3DBlob* Compile(const std::string& src, const char* entry, const char* profile, uint64_t& hash);
    // Blit's pipeline
    ID3D12PipelineState* EnsureBlitPipeline(DXGI_FORMAT rtv, bool over = false);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC FullScreenPipelineDesc(ID3DBlob* vs, ID3DBlob* ps, DXGI_FORMAT rtv) const;
    // Init, in order, each callee right after its caller
    bool CreateDevice();
    bool CreateSwapChain(HWND hwnd);
    void CreateHeaps();
    uint32_t CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE t, uint32_t n, bool visible, ComPtr<ID3D12DescriptorHeap>& out);
    void CreateBackBufferViews();
    bool CreateRootSignature();
    bool CreateRootLayout(ComPtr<ID3D12RootSignature>& signature, uint32_t srvCount);
    void CreateFrames();
    void CreateGammaLut();
    void LoadSettings();
    // Present, in call order, each callee right after its caller; DrawFrame runs the two after it
    void FinishCapture(const Surface& front);
    void ResizeSwap();
    void UploadGammaRamp();
    void DrawFrame(Target* t, uint32_t bi);
    void BlitFrame(Target& t);
    void RenderUi();
    void ReleaseOldTextures();
    void ResetFrame();
    void CountFps();
    void ApplySettings();
    ComPtr<ID3D12Resource> Shrink(ID3D12Resource* src, D3D12_RESOURCE_STATES& st, DXGI_FORMAT fmt, uint32_t w,
                                  uint32_t h, const ShrinkOptions& o = {});
    bool ReadBack(ID3D12Resource* res, uint32_t w, uint32_t h, std::vector<uint8_t>& out, uint32_t texelBytes = 4);
    void CapStep(const Surface& rt);
    // a resource CapSave shrinks to w x h and writes, in state *state, colour times mul
    struct CapImage {
        ID3D12Resource* res;
        D3D12_RESOURCE_STATES* state;
        DXGI_FORMAT fmt;
        uint32_t w;
        uint32_t h;
        float mul = 1;
    };
    void CapSave(const CapImage& img, const char* name);
    void CapSave(Target& t, const char* name);
    // a surface's place in targets_: its key, console size and entry, end when it has none
    struct TargetSlot {
        uint32_t data;
        uint64_t key;
        uint32_t gw;
        uint32_t gh;
        std::unordered_map<uint64_t, Target>::iterator it;
        bool sized;  // the entry is there at the surface's size
    };
    Target* FindTarget(const NativeSurfaceView& s, bool depth);
    Target* EnsureTarget(const NativeSurfaceView& s, bool depth);
    // EnsureTarget's steps, in call order
    TargetSlot FindTargetSlot(const NativeSurfaceView& s, bool depth, uint64_t alt);
    uint64_t SizedTargetKey(uint32_t data, bool depth, uint32_t gw, uint32_t gh) const;
    bool TargetStale(uint32_t data) const;
    void ReleaseTarget(std::unordered_map<uint64_t, Target>::iterator it);
    bool CreateTargetResource(Target& t, const Surface& s);
    bool CreateTargetView(Target& t);
    // UploadTarget, then its step
    void UploadTarget(Target& t, const NativeSurfaceView& s);
    ComPtr<ID3D12Resource> CreatePixelTexture(const std::vector<uint8_t>& px, uint32_t pitch, uint32_t w, uint32_t h);
    // Clear's arguments past the state
    struct ClearArgs {
        uint32_t count;
        const uint8_t* rects;
        uint32_t flags;
        uint32_t color;
        float z;
        uint32_t stencil;
    };
    void ClearTarget(Target& t, const NativeClearPacket& s, const ClearArgs& c, std::vector<D3D12_RECT>& rs);
    void ClearChannels(Target& t, const float col[4], uint8_t mask, const std::vector<D3D12_RECT>& rs);
    ID3D12PipelineState* EnsureClearPipeline(DXGI_FORMAT rtv, uint8_t mask);
    using CopyList = NativeCopyPacket;
    void CopyByDraw(const Target& src_t, ID3D12Resource* src_res, D3D12_RESOURCE_STATES& src_state, Target& dst_t,
                    const CopyList& l);
    void CopyByRegion(const Target& src_t, ID3D12Resource* src_res, D3D12_RESOURCE_STATES& src_state, Target& dst_t,
                      const CopyList& l);
    // the target as a guest sized BGRA copy source, and the shrunk copy that holds it when it is not one already
    struct CopySource {
        ID3D12Resource* res;
        ComPtr<ID3D12Resource> down;
    };
    CopySource PrepareCopySource(Target& t, const ShrinkOptions& o);
    // RecordLate's steps, under late_lock_
    struct Late;
    void ResetLate(Late& l, const Target& t);
    ID3D12Resource* PrepareLateSource(Target& t, Late& l);
    void RecordLateCopy(Late& l, uint32_t slot, ID3D12Resource* src);

    ComPtr<IDXGIFactory4> factory_;
    ComPtr<ID3D12Device> dev_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<IDXGISwapChain3> swap_;
    ComPtr<ID3D12Resource> bb_[kFrames];
    ComPtr<ID3D12Fence> fence_;
    HANDLE event_ = nullptr;
    bool ready_ = false;  // Init got as far as ImGui's renderer
    uint64_t fence_value_ = 0;
    Frame frames_[kFrames];
    uint64_t frame_ = 0;
    // texture view sets made since the descriptor ring last started over, by a hash of their resources and views, to
    // their first slot; resources freed in that time go to the frame's garbage, so no other one takes their address
    std::unordered_map<uint64_t, uint32_t> view_sets_;
    uint64_t view_sets_frame_ = UINT64_MAX;
    // the constants last uploaded in this command list, reused while a draw's are the same; 0 after a submit
    decltype(State::vsc) last_vsc_{};
    D3D12_GPU_VIRTUAL_ADDRESS last_vsc_gpu_ = 0;
    DrawConstants last_dc_{};
    D3D12_GPU_VIRTUAL_ADDRESS last_dc_gpu_ = 0;
    ComPtr<ID3D12GraphicsCommandList> cl_;
    ComPtr<ID3D12DescriptorHeap> srv_heap_;
    ComPtr<ID3D12DescriptorHeap> smp_heap_;
    ComPtr<ID3D12DescriptorHeap> rtv_heap_;
    ComPtr<ID3D12DescriptorHeap> dsv_heap_;
    ComPtr<ID3D12DescriptorHeap> ui_heap_;
    uint32_t srv_inc_ = 0;
    uint32_t smp_inc_ = 0;
    uint32_t rtv_inc_ = 0;
    uint32_t dsv_inc_ = 0;
    std::vector<uint32_t> free_rtv_;
    std::vector<uint32_t> free_dsv_;
    ComPtr<ID3D12RootSignature> root_;
    std::unordered_map<uint64_t, ComPtr<ID3DBlob>> blobs_;
    struct ProgramBinding {
        ID3DBlob* code = nullptr;  // Lifetime owned by blobs_.
        uint64_t hash = 0;
        bool native = false;
    };
    std::unordered_map<uint64_t, ProgramBinding> vertexPrograms_, pixelPrograms_;
    mc3pc::RenderAudit audit_{app::ExeDir()};
    bool packetFrame_ = false;
    bool captureVehicle_ = false;
    unsigned vehicleDraw_ = 0;
#ifdef MC3_NATIVE_SHADERS
    bool remasterFrame_ = false;
#include "gpu/mc3/remaster/SceneLightingState.inl"
    std::unordered_map<uint64_t, ComPtr<ID3D12Resource>> hudLibrary_;
    void PrepareHud(const NativeDrawPacket&, const DrawShaders&, DrawTextures&);
    ID3D12PipelineState* MaterialPipeline(const NativeDrawPacket& packet, const DrawTextures& stages,
                                          const DrawShaders& sh, const PsoKey& base, uint32_t prim, uint32_t count);
    ID3DBlob* UseNativeProgram(const NativeShader& program);
#endif
    std::unordered_map<uint64_t, ComPtr<ID3D12PipelineState>> psos_;
    // Repeated material draws share these keys. Keep the original cache
    // hashes for misses and compare every byte before reusing a result.
    PsoKey lastPipelineKey_{};
    ID3D12PipelineState* lastPipeline_ = nullptr; // owned by psos_ for device lifetime
    PixelKey lastPixelKey_{};
    uint64_t lastPixelHash_ = 0;
    uint64_t PixelHash(const PixelKey& key) {
        if (lastPixelHash_ && !std::memcmp(&key, &lastPixelKey_, sizeof(key))) return lastPixelHash_;
        std::memcpy(&lastPixelKey_, &key, sizeof(key));
        return lastPixelHash_ = Hash(&key, sizeof(key));
    }
    std::unordered_map<uint64_t, uint32_t> samplers_;
    uint32_t smp_used_ = 0;
    uint32_t lastSamplerSlot_ = UINT32_MAX;
    D3D12_SAMPLER_DESC lastSamplers_[4]{};
    std::unordered_map<uint64_t, Target> targets_;
    std::unordered_map<uint32_t, uint64_t> target_used_;  // target address to the frame it was last used
    std::array<UsedTarget, 4> recent_used_{};
    uint32_t recent_used_next_ = 0;
    DrawBinds binds_;
    std::unordered_map<uint64_t, Tex> textures_;  // by data address, a P8 texture's with its palette's above
    std::unordered_map<uint64_t, Tex> pack_textures_;  // texture pack images by key, kept for the run
    std::unordered_map<uint64_t, ComPtr<ID3D12PipelineState>> blit_psos_;
    Extension* ext_ = nullptr;
    // one frame capture: every draw in a text file, each target as the frame leaves it, the textures it read
    CaptureLog cap_;
    struct CapTex {
        ComPtr<ID3D12Resource> res;
        DXGI_FORMAT fmt;
        uint32_t data;
        uint32_t w;
        uint32_t h;
    };
    std::vector<CapTex> cap_tex_;
    ComPtr<ID3D12Resource> lut_;
    D3D12_RESOURCE_STATES lut_state_ = D3D12_RESOURCE_STATE_COPY_DEST;
    uint8_t ramp_[768] = {};
    bool ramp_dirty_ = false;
    bool gamma_ = false;
    Target* bound_rt_ = nullptr;
    Target* bound_ds_ = nullptr;
    Target* draw_rt_ = nullptr;  // the draw's targets, the bound ones go when a texture's copy is drawn
    Target* draw_ds_ = nullptr;
    uint32_t guest_w_ = 640;
    uint32_t guest_h_ = 480;
    uint32_t bb_w_ = 0;
    uint32_t bb_h_ = 0;
    float scale_ = 1.0f;
    // surfaces locked without a wait: copies in flight, the newest finished one goes to guest memory
    struct Late {
        ComPtr<ID3D12Resource> rb[kFrames];
        ComPtr<ID3D12Resource> down;
        D3D12_RESOURCE_STATES down_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
        uint64_t fence[kFrames] = {};
        uint64_t frame[kFrames] = {};
        uint64_t delivered = 0;
        uint32_t gw = 0;
        uint32_t gh = 0;
        uint32_t row_pitch = 0;
        uint32_t next = 0;
    };
    std::unordered_map<uint32_t, Late> late_;
    std::mutex late_lock_;                      // DeliverLate runs on the title's thread
    std::atomic<uint64_t> presents_seen_{0};    // presents_ for DeliverLate
    std::atomic<uint64_t> present_fence_[kFrames + 1] = {};  // by presents_, for WaitGpuFrame
    Assembled asm_;  // kept between draws for its buffers
    // visibility tests: an occlusion query per counted draw, summed into report memory once the GPU is done
    struct Query {
        uint32_t index;
        float samples_per_pixel;  // host samples one console pixel covers
    };
    struct Report {
        uint32_t va;
        std::vector<Query> queries;
        uint64_t fence;
    };
    ComPtr<ID3D12QueryHeap> query_heap_;
    ComPtr<ID3D12Resource> query_rb_;
    const uint64_t* query_counts_ = nullptr;
    uint32_t query_next_ = 0;
    std::vector<Query> counted_;  // since the last ClearReport
    std::deque<Report> reports_;
    bool tearing_ = false;
    uint64_t presents_ = 0;
    ComPtr<ID3D12Resource> post_;
    D3D12_RESOURCE_STATES postState_{};
    uint32_t reflection_=1;
    bool PostProcess(Target& t);

    double fps_ = 0;
    std::chrono::steady_clock::time_point fps_t_ = std::chrono::steady_clock::now();
    uint64_t fps_n_ = 0;
};

bool D3D12Backend::Init(uint32_t width, uint32_t height) {
    g_reversed_depth = true;
    guest_w_ = width;
    guest_h_ = height;
    HWND hwnd = static_cast<HWND>(app::Window());
    if (!CreateDevice()) return false;
    if (!CreateSwapChain(hwnd)) return false;
    CreateHeaps();
    CreateBackBufferViews();
    if (!CreateRootSignature()) return false;
    CreateFrames();
    CreateGammaLut();
    ready_ = ImGui_ImplDX12_Init(dev_.Get(), kFrames, DXGI_FORMAT_B8G8R8A8_UNORM, ui_heap_.Get(),
                                 ui_heap_->GetCPUDescriptorHandleForHeapStart(),
                                 ui_heap_->GetGPUDescriptorHandleForHeapStart());
    LoadSettings();
    Begin();
    LOGI("d3d12: %ux%u guest, %ux%u window, render scale %.3f", width, height, bb_w_, bb_h_, scale_);
    return true;
}

// another renderer may take the window next: the GPU finishes and ImGui lets go first
D3D12Backend::~D3D12Backend() {
    if (ready_) {
        Flush();
        std::lock_guard lock(app::UiLock());
        ImGui_ImplDX12_Shutdown();
    }
    if (event_) CloseHandle(event_);
}

bool D3D12Backend::CreateDevice() {
    if (GetEnvironmentVariableW(L"XBE_D3D12_DEBUG", nullptr, 0)) {
        ComPtr<ID3D12Debug> dbg;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dbg)))) dbg->EnableDebugLayer();
    }
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)))) return false;
    // dedicated GPU first on hybrid laptops
    ComPtr<IDXGIFactory6> f6;
    ComPtr<IDXGIAdapter1> adapter;
    if (SUCCEEDED(factory_.As(&f6))) {
        f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
    }
    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev_))) &&
        FAILED(D3D12CreateDevice((adapter = nullptr).Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&dev_)))) {
        LOGE("d3d12: no device");
        return false;
    }
    DXGI_ADAPTER_DESC1 ad{};
    if (adapter) adapter->GetDesc1(&ad);
#ifdef MC3_NATIVE_SHADERS
    if (ad.DedicatedVideoMemory < (uint64_t(3)<<30)) pavingSize_ = 2048;
#endif
    LOGR("D3D12 adapter: %ls", adapter ? ad.Description : L"default");
    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    dev_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_));
    ComPtr<IDXGIFactory5> f5;
    BOOL tear = FALSE;
    if (SUCCEEDED(factory_.As(&f5))) f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tear, sizeof(tear));
    tearing_ = tear;
    return true;
}

bool D3D12Backend::CreateSwapChain(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    bb_w_ = std::max<LONG>(rc.right - rc.left, 1);
    bb_h_ = std::max<LONG>(rc.bottom - rc.top, 1);
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = bb_w_;
    sd.Height = bb_h_;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = kFrames;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.Flags = tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
    ComPtr<IDXGISwapChain1> sc1;
    if (FAILED(factory_->CreateSwapChainForHwnd(queue_.Get(), hwnd, &sd, nullptr, nullptr, &sc1))) {
        LOGE("d3d12: no swap chain");
        return false;
    }
    factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    sc1.As(&swap_);
    return true;
}

uint32_t D3D12Backend::CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE t, uint32_t n, bool visible,
                                  ComPtr<ID3D12DescriptorHeap>& out) {
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = t;
    hd.NumDescriptors = n;
    hd.Flags = visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    dev_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&out));
    return dev_->GetDescriptorHandleIncrementSize(t);
}

void D3D12Backend::CreateBackBufferViews() {
    for (int i = 0; i < kFrames; i++) {
        swap_->GetBuffer(i, IID_PPV_ARGS(&bb_[i]));
        dev_->CreateRenderTargetView(bb_[i].Get(), nullptr, Cpu(rtv_heap_.Get(), kRtvCount + i, rtv_inc_));
    }
}

void D3D12Backend::CreateHeaps() {
    srv_inc_ = CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSrvCount + 3, true, srv_heap_);
    smp_inc_ = CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, kSamplerCount, true, smp_heap_);
#ifdef MC3_NATIVE_SHADERS
    constexpr uint32_t rtvTotal = kLightBase + LightMapCount + 1;
#else
    constexpr uint32_t rtvTotal = kRtvCount + kFrames + 18;
#endif
    rtv_inc_ = CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, rtvTotal, false, rtv_heap_);
    dsv_inc_ = CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, kDsvCount + 1, false, dsv_heap_);
    CreateHeap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, true, ui_heap_);
    for (uint32_t i = kRtvCount; i-- > 0;) free_rtv_.push_back(i);
    for (uint32_t i = kDsvCount; i-- > 0;) free_dsv_.push_back(i);
}

bool D3D12Backend::CreateRootSignature() {
    return CreateRootLayout(root_, 4);
}

bool D3D12Backend::CreateRootLayout(ComPtr<ID3D12RootSignature>& signature, uint32_t srvCount) {
    D3D12_DESCRIPTOR_RANGE ranges[3] = {};
    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[0].NumDescriptors = srvCount;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
    ranges[1].NumDescriptors = 4;
    D3D12_ROOT_PARAMETER params[5] = {};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[1].Descriptor.ShaderRegister = 1;
    for (int i = 0; i < 2; i++) {
        params[2 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2 + i].DescriptorTable.NumDescriptorRanges = 1;
        params[2 + i].DescriptorTable.pDescriptorRanges = &ranges[i];
        params[2 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    }
    D3D12_ROOT_SIGNATURE_DESC rsd{};
    rsd.NumParameters = 4;
    rsd.pParameters = params;
#ifdef MC3_NATIVE_SHADERS
    if (srvCount==6) {
        // The fixed cloud descriptor sits between the two dynamic ranges.
        ranges[2] = ranges[0];
        ranges[2].NumDescriptors = 3;
        ranges[2].BaseShaderRegister = 7;
        ranges[2].OffsetInDescriptorsFromTableStart = srvCount;
        std::swap(ranges[1],ranges[2]);
        params[2].DescriptorTable.NumDescriptorRanges = 2;
        params[3].DescriptorTable.pDescriptorRanges = &ranges[2];
    }
    D3D12_DESCRIPTOR_RANGE materials{};
    D3D12_STATIC_SAMPLER_DESC stoneSampler{};
    if (srvCount == 4 || srvCount == 6) {
        materials.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        // Main materials use t4/t5 for paving and t6 for the sky.
        // Lighting owns t4 for shadow depth and binds only the sky here.
        materials.BaseShaderRegister = srvCount==4 ? 4u : 6u;
        materials.NumDescriptors = srvCount==4 ? 3u : 1u;
        params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params[4].DescriptorTable = {1,&materials};
        rsd.NumParameters = 5;
        stoneSampler.Filter = D3D12_FILTER_ANISOTROPIC;
        stoneSampler.AddressU = stoneSampler.AddressV = stoneSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        stoneSampler.MaxAnisotropy = 16;
        stoneSampler.MaxLOD = D3D12_FLOAT32_MAX;
        stoneSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        stoneSampler.ShaderRegister = 4;
        stoneSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        rsd.NumStaticSamplers = 1;
        rsd.pStaticSamplers = &stoneSampler;
    }
#endif
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> rs;
    ComPtr<ID3DBlob> err;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &rs, &err))) return false;
    return SUCCEEDED(dev_->CreateRootSignature(0, rs->GetBufferPointer(), rs->GetBufferSize(),
                                                IID_PPV_ARGS(&signature)));
}

void D3D12Backend::CreateFrames() {
    for (auto& f : frames_) {
        dev_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.alloc));
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC bd = BufferDesc(kUploadSize);
        dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                      IID_PPV_ARGS(&f.upload));
        f.upload->Map(0, nullptr, reinterpret_cast<void**>(&f.map));
    }
    dev_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    dev_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frames_[0].alloc.Get(), nullptr, IID_PPV_ARGS(&cl_));
}

// gamma ramp as a 256 x 1 lookup
void D3D12Backend::CreateGammaLut() {
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = Texture2DDesc(DXGI_FORMAT_B8G8R8A8_UNORM, 256, 1);
    dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                  IID_PPV_ARGS(&lut_));
}

void D3D12Backend::LoadSettings() {
    scale_ = app::RenderScale(guest_h_);
    texturedumper::Update();
    ext_ = g_extension.get();
    if (ext_) {
        ext_->Settings();
        ext_->Reset(*this);
    }
}

void D3D12Backend::Begin() {
    ID3D12DescriptorHeap* heaps[] = {srv_heap_.Get(), smp_heap_.Get()};
    cl_->SetDescriptorHeaps(2, heaps);
    cl_->SetGraphicsRootSignature(root_.Get());
    bound_rt_ = bound_ds_ = nullptr;
    binds_ = {};
}

void D3D12Backend::Submit(bool wait) {
    last_vsc_gpu_ = 0;
    last_dc_gpu_ = 0;
    for (auto& entry : smallGeometry_) entry.bytes=0;
#ifdef MC3_NATIVE_SHADERS
    axisBuffer_ = 0;
    shadows_.Reset(); // The next submission can reuse this upload arena.
#endif
    cl_->Close();
    ID3D12CommandList* lists[] = {cl_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), ++fence_value_);
    Frame& f = CurrentFrame();
    f.fence = fence_value_;
    if (wait) {
        WaitFence(fence_value_);
        f.alloc->Reset();
        f.garbage.clear();
        f.used = 0;
        f.srv = 0;
        view_sets_.clear();
        cl_->Reset(f.alloc.Get(), nullptr);
        Begin();
    }
}

// the GPU is idle after it: every report asked for so far is written, as a title waiting on one expects
void D3D12Backend::Flush() {
    Submit(true);
    DeliverReports();
}

void D3D12Backend::WaitFence(uint64_t value) {
    fence_->SetEventOnCompletion(value, event_);
    WaitForSingleObject(event_, INFINITE);
}

void D3D12Backend::SetFullViewport(uint32_t w, uint32_t h) {
    D3D12_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
    D3D12_RECT scissor{0, 0, LONG(w), LONG(h)};
    cl_->RSSetViewports(1, &vp);
    cl_->RSSetScissorRects(1, &scissor);
    binds_ = {};
}

// one w x h colour target for a Blit, the draw's bound targets forgotten
void D3D12Backend::SetBlitTarget(D3D12_CPU_DESCRIPTOR_HANDLE rtv, uint32_t w, uint32_t h) {
    cl_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    bound_rt_ = bound_ds_ = nullptr;
    SetFullViewport(w, h);
}

D3D12Backend::Alloc D3D12Backend::Upload(uint64_t size, uint64_t align) {
    Frame& f = CurrentFrame();
    g_perf.upload += size;
    if (audit_.enabled) audit_.count.uploadBytes += size;
    uint64_t o = (f.used + align - 1) & ~(align - 1);
    if (o + size <= kUploadSize) {
        f.used = o + size;
        return {f.upload.Get(), o, f.map + o, f.upload->GetGPUVirtualAddress() + o};
    }
    // too big for the ring: a buffer of its own, released with the frame
    g_perf.overflow++;
    ComPtr<ID3D12Resource> r;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD};
    constexpr uint64_t kOwnAlign = 0x10000;  // a committed buffer's size granularity
    D3D12_RESOURCE_DESC bd = BufferDesc((size + kOwnAlign - 1) & ~(kOwnAlign - 1));
    dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                  IID_PPV_ARGS(&r));
    uint8_t* p = nullptr;
    r->Map(0, nullptr, reinterpret_cast<void**>(&p));
    f.garbage.push_back(r);
    return {r.Get(), 0, p, r->GetGPUVirtualAddress()};
}

uint32_t D3D12Backend::AllocSrvSlots(uint32_t n) {
    Frame& f = CurrentFrame();
    const uint32_t per = kSrvCount / kFrames;
    if (f.srv + n > per) {
        LOG_FIRST(4, "d3d12: descriptor ring wrapped within a frame");
        f.srv = 0;
        view_sets_.clear();
    }
    uint32_t i = uint32_t(frame_ % kFrames) * per + f.srv;
    f.srv += n;
    return i;
}

void D3D12Backend::Transition(ID3D12Resource* r, D3D12_RESOURCE_STATES& cur, D3D12_RESOURCE_STATES want) {
    if (cur == want) return;
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = cur;
    b.Transition.StateAfter = want;
    cl_->ResourceBarrier(1, &b);
    cur = want;
}

// a resized target gives back its view and its resources
void D3D12Backend::ReleaseTarget(std::unordered_map<uint64_t, Target>::iterator it) {
    if (bound_rt_ == &it->second || bound_ds_ == &it->second) bound_rt_ = bound_ds_ = nullptr;
    (it->second.depth ? free_dsv_ : free_rtv_).push_back(it->second.view);
    CurrentFrame().garbage.push_back(it->second.res);
    if (it->second.fb) CurrentFrame().garbage.push_back(it->second.fb);
    targets_.erase(it);
}

// the host texture of a new target, at render scale or the extension's
bool D3D12Backend::CreateTargetResource(Target& t, const Surface& s) {
    float sc = scale_;
    t.environment=t.gw==256 && t.gh==256 && s.data &&
        s.data==(t.depth?mc3::envDepth:mc3::envColor).load(std::memory_order_acquire);
    if(t.environment) sc*=reflection_==0?.5f:reflection_==2?2.f:1.f;
    if (ext_) ext_->MakeTarget(s, t.depth, t.gw, t.gh, sc, t.fmt);
    t.w = std::max(1u, uint32_t(std::lround(t.gw * sc)));
    t.h = std::max(1u, uint32_t(std::lround(t.gh * sc)));
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = Texture2DDesc(DXGI_FORMAT_UNKNOWN, t.w, t.h);
    D3D12_CLEAR_VALUE cv{};
    if (t.depth) {
        td.Format = kDepthTypeless;
        td.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        cv.Format = kDepthFormat;
        cv.DepthStencil.Depth = kDepthFar;
        t.state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    } else {
        td.Format = t.fmt;
        td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        cv.Format = td.Format;
        t.state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    return SUCCEEDED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, t.state, &cv,
                                                   IID_PPV_ARGS(&t.res)));
}

// a view from the free pool, cleared; false when the pool is empty
bool D3D12Backend::CreateTargetView(Target& t) {
    auto& pool = t.depth ? free_dsv_ : free_rtv_;
    if (pool.empty()) return false;
    t.view = pool.back();
    pool.pop_back();
    if (t.depth) {
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format = kDepthFormat;
        dv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        dev_->CreateDepthStencilView(t.res.Get(), &dv, Cpu(dsv_heap_.Get(), t.view, dsv_inc_));
        cl_->ClearDepthStencilView(Cpu(dsv_heap_.Get(), t.view, dsv_inc_),
                                   D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, kDepthFar, 0, 0, nullptr);
    } else {
        dev_->CreateRenderTargetView(t.res.Get(), nullptr, Cpu(rtv_heap_.Get(), t.view, rtv_inc_));
        float black[4] = {0, 0, 0, 0};
        cl_->ClearRenderTargetView(Cpu(rtv_heap_.Get(), t.view, rtv_inc_), black, 0, nullptr);
    }
    return true;
}

// a smaller depth surface laid on the depth buffer's memory is a target of its own
uint64_t D3D12Backend::SizedTargetKey(uint32_t data, bool depth, uint32_t gw, uint32_t gh) const {
    uint64_t key = TargetMapKey(data, depth);
    bool small_depth = depth && (gw != guest_w_ || gh != guest_h_);
    if (!small_depth) return key;
    return key | uint64_t(gw) << kKeyWidthShift | uint64_t(gh) << kKeyHeightShift;
}

// alt: the extension's bits of the key
D3D12Backend::TargetSlot D3D12Backend::FindTargetSlot(const NativeSurfaceView& s, bool depth, uint64_t alt) {
    TargetSlot slot;
    slot.data = mem::VirtualFromPhysical(s.data);
    SurfaceSize(s, slot.gw, slot.gh);
    slot.key = SizedTargetKey(slot.data, depth, slot.gw, slot.gh) | alt;
    slot.it = targets_.find(slot.key);
    slot.sized = slot.it != targets_.end() && slot.it->second.gw == slot.gw && slot.it->second.gh == slot.gh;
    return slot;
}

// the surface's target at its size, null when there is none
Target* D3D12Backend::FindTarget(const NativeSurfaceView& s, bool depth) {
    if (!s.header) return nullptr;
    uint64_t alt = 0;
    if (ext_ && !ext_->TargetKey(s, depth, alt)) return nullptr;
    TargetSlot slot = FindTargetSlot(s, depth, alt);
    if (!slot.sized) return nullptr;
    UpdateTargetUsed(slot.data);
    return &slot.it->second;
}

// the surface's target, made again at its size when that changed
Target* D3D12Backend::EnsureTarget(const NativeSurfaceView& s, bool depth) {
    if (!s.header) return nullptr;
    uint64_t alt = 0;
    if (ext_ && !ext_->TargetKey(s, depth, alt)) return nullptr;
    TargetSlot slot = FindTargetSlot(s, depth, alt);
    UpdateTargetUsed(slot.data);
    if (slot.sized) return &slot.it->second;
    if (slot.it != targets_.end()) ReleaseTarget(slot.it);
    Target t;
    t.depth = depth;
    t.gw = slot.gw;
    t.gh = slot.gh;
    if (!CreateTargetResource(t, s)) return nullptr;
    g_perf.targets++;
    // an empty pool drops the new resource with t
    if (!CreateTargetView(t)) return nullptr;
    t.data = slot.data;
    t.bytes = GuestPitch(slot.gw) * slot.gh;
    if (depth) t.bytes = slot.gw * slot.gh * 4;
    t.epoch = DirtyEpoch(slot.data, t.bytes);
    t.sig = MemSig(slot.data, t.bytes);
    auto& ref = targets_[slot.key] = std::move(t);
    return &ref;
}

void D3D12Backend::UpdateTargetUsed(uint32_t data) {
    for (const UsedTarget& u : recent_used_) {
        if (u.data == data && u.frame == frame_) return;
    }
    target_used_[data] = frame_;
    recent_used_[recent_used_next_++ % recent_used_.size()] = {data, frame_};
}

template <class Input>
bool D3D12Backend::BindTargets(const Input& s) {
    Target* rt = EnsureTarget(s.rt, false);
    bool usesDepth;
    if constexpr (kPacket<Input>) usesDepth = s.pipeline.zen || s.pipeline.sten;
    else usesDepth = s.rs[kRsZEnable] || s.rs[kRsStencilEnable];
    Target* ds = usesDepth ? EnsureTarget(s.zs, true) : nullptr;
    if (rt && ds && (rt->w != ds->w || rt->h != ds->h)) ds = nullptr;
    if (!rt && !ds) return false;
    if (rt) {
        if (LatchCpuWrite(*rt)) UploadTarget(*rt, s.rt);
        Transition(rt->res.Get(), rt->state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        rt->drawn = true;
    }
    if (ds) {
        Transition(ds->res.Get(), ds->state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        ds->drawn = true;
    }
    if (rt != bound_rt_ || ds != bound_ds_) {
        D3D12_CPU_DESCRIPTOR_HANDLE rh = rt ? Cpu(rtv_heap_.Get(), rt->view, rtv_inc_) : D3D12_CPU_DESCRIPTOR_HANDLE{};
        D3D12_CPU_DESCRIPTOR_HANDLE dh = ds ? Cpu(dsv_heap_.Get(), ds->view, dsv_inc_) : D3D12_CPU_DESCRIPTOR_HANDLE{};
        cl_->OMSetRenderTargets(rt ? 1 : 0, rt ? &rh : nullptr, FALSE, ds ? &dh : nullptr);
        bound_rt_ = rt;
        bound_ds_ = ds;
    }
    return true;
}

constexpr uint64_t kDepthCopyKey = ~0ull;  // DepthCopy's pipeline in blit_psos_

// DepthCopy's pipeline, kept in blit_psos_: writes depth only, always passing; null when it can't be made
ID3D12PipelineState* D3D12Backend::EnsureDepthCopyPipeline() {
    auto& pso = blit_psos_[kDepthCopyKey];
    if (pso) return pso.Get();
    uint64_t h;
    ID3DBlob* vs = Compile(kDepthHlsl, "vs", "vs_5_0", h);
    ID3DBlob* ps = Compile(kDepthHlsl, "psmain", "ps_5_0", h);
    if (!vs || !ps) return nullptr;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
    p.pRootSignature = root_.Get();
    p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    p.SampleMask = UINT_MAX;
    p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    p.RasterizerState.DepthClipEnable = TRUE;
    p.DepthStencilState.DepthEnable = TRUE;
    p.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    p.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    p.DSVFormat = kDepthFormat;
    p.SampleDesc.Count = 1;
    if (FAILED(dev_->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)))) return nullptr;
    return pso.Get();
}

// src's depth drawn into dst's depth buffer
void D3D12Backend::DrawDepthCopy(Target& src, Target& dst, ID3D12PipelineState* pso) {
    if (cap_.file) fprintf(cap_.file, "%04u depth copy %08X to %08X\n", cap_.i++, src.data, dst.data);
    Transition(src.res.Get(), src.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Transition(dst.res.Get(), dst.state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    D3D12_CPU_DESCRIPTOR_HANDLE dh = Cpu(dsv_heap_.Get(), dst.view, dsv_inc_);
    cl_->OMSetRenderTargets(0, nullptr, FALSE, &dh);
    SetFullViewport(dst.w, dst.h);
    uint32_t slot = AllocSrvSlots(1);
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = kDepthRead;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    dev_->CreateShaderResourceView(src.res.Get(), &sv, Cpu(srv_heap_.Get(), slot, srv_inc_));
    Alloc cb = Upload(256, 256);
    DrawFullScreen(pso, cb.gpu, slot);
    dst.drawn = true;
    bound_rt_ = bound_ds_ = nullptr;
}

// a depth buffer drawn as colour into another depth buffer's memory: copied as depth
template <class Input>
bool D3D12Backend::DepthCopy(const Input& s, NativeTextureBindings& images) {
    if (!s.rt.header) return false;
    const auto& image = [&]() -> const NativeTextureBinding& {
        if constexpr (kPacket<Input>) return s.images[0];
        else return images.resolve(0, s.textures[0]);
    }();
    const auto& d = image.desc;
    if (!image || image.format->depth || d.cube || d.depth != 1) return false;
    uint32_t gw;
    uint32_t gh;
    SurfaceSize(s.rt, gw, gh);
    auto di = targets_.find(SizedTargetKey(mem::VirtualFromPhysical(s.rt.data), true, gw, gh));
    auto si = targets_.find(SizedTargetKey(d.data, true, d.width, d.height));
    if (di == targets_.end() || si == targets_.end() || di == si) return false;
    Target& dst = di->second;
    Target& src = si->second;
    ID3D12PipelineState* pso = EnsureDepthCopyPipeline();
    if (!pso) return false;
    DrawDepthCopy(src, dst, pso);
    if (audit_.enabled) {
        ++audit_.count.depthBlits;
        if constexpr (kPacket<Input>) ++audit_.count.packetDepth;
    }
    return true;
}

// BGRA pixels into a new w x h texture, left as a shader resource
ComPtr<ID3D12Resource> D3D12Backend::CreatePixelTexture(const std::vector<uint8_t>& px, uint32_t pitch, uint32_t w,
                                                        uint32_t h) {
    ComPtr<ID3D12Resource> tex;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = Texture2DDesc(DXGI_FORMAT_B8G8R8A8_UNORM, w, h);
    dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                  IID_PPV_ARGS(&tex));
    uint32_t row = UploadPitch(w * 4);
    Alloc a = Upload(uint64_t(row) * h, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    for (uint32_t y = 0; y < h; y++) std::memcpy(a.cpu + size_t(y) * row, &px[size_t(y) * pitch], w * 4);
    D3D12_TEXTURE_COPY_LOCATION dst{tex.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION src{a.res, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    src.PlacedFootprint.Offset = a.off;
    src.PlacedFootprint.Footprint = {DXGI_FORMAT_B8G8R8A8_UNORM, w, h, 1, row};
    cl_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    D3D12_RESOURCE_STATES st = D3D12_RESOURCE_STATE_COPY_DEST;
    Transition(tex.Get(), st, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return tex;
}

// CPU pixels of a color surface into its host target, scaled
void D3D12Backend::UploadTarget(Target& t, const NativeSurfaceView& s) {
    g_perf.rtups++;
    TextureDesc d;
    if (!DescribeSurface(s, d) || Format(d.format).depth) return;
    std::vector<uint8_t> px;
    uint32_t pitch;
    // after a Sync only the pixels the CPU changed go over the picture, which stays at render scale
    bool over = !t.drawn && d.width == t.gw && d.height == t.gh && t.read.size() == size_t(t.gw) * t.gh * 4;
    if (over) {
        LOG_FIRST(4, "d3d12: CPU pixels drawn over target %08X", t.data);
        pitch = t.gw * 4;
        px = LatchCpuChanges(t);
    } else {
        DecodeLevel(d, 0, 0, static_cast<const uint8_t*>(kernel::HostPtr(d.data)), nullptr, px, pitch);
    }
    ComPtr<ID3D12Resource> tex = CreatePixelTexture(px, pitch, d.width, d.height);
    Transition(t.res.Get(), t.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    SetBlitTarget(Cpu(rtv_heap_.Get(), t.view, rtv_inc_), t.w, t.h);
    float uv[4] = {0, 0, 1, 1};
    float mul = 1 / t.range;
    Blit(tex.Get(), kBgra, uv, {.alpha = true, .mul = mul, .rtv = t.fmt, .over = over});
    CurrentFrame().garbage.push_back(tex);
    t.epoch = DirtyEpoch(t.data, t.bytes);
    t.sig = MemSig(t.data, t.bytes);
}

// samplers_ key of the full screen passes' samplers, apart from the stage samplers' hashed keys
constexpr uint64_t kBlitSamplerKey = 0xB117;

// four clamp samplers: linear at slot 0, point at slots 1 to 3
uint32_t D3D12Backend::EnsureBlitSamplers() {
    uint64_t key = kBlitSamplerKey;
    auto it = samplers_.find(key);
    uint32_t si;
    if (it == samplers_.end()) {
        if (smp_used_ + 4 > kSamplerCount) {
            samplers_.clear(); lastSamplerSlot_ = UINT32_MAX;
            smp_used_ = 0;
        }
        si = smp_used_;
        smp_used_ += 4;
        for (int i = 0; i < 4; i++) {
            D3D12_SAMPLER_DESC sd{};
            sd.Filter = i == 0 ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
            sd.AddressU = sd.AddressV = sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            sd.MaxLOD = D3D12_FLOAT32_MAX;
            dev_->CreateSampler(&sd, Cpu(smp_heap_.Get(), si + i, smp_inc_));
        }
        samplers_[key] = si;
    } else {
        si = it->second;
    }
    return si;
}

// the full screen triangle: cb at b0 and b1, views at srv_slot; without a sampler slot EnsureBlitSamplers gives it
void D3D12Backend::DrawFullScreen(ID3D12PipelineState* pso, D3D12_GPU_VIRTUAL_ADDRESS cb, uint32_t srv_slot,
                                  std::optional<uint32_t> sampler_slot) {
    binds_ = {};
    cl_->SetPipelineState(pso);
    cl_->SetGraphicsRootConstantBufferView(0, cb);
    cl_->SetGraphicsRootConstantBufferView(1, cb);
    cl_->SetGraphicsRootDescriptorTable(2, Gpu(srv_heap_.Get(), srv_slot, srv_inc_));
    // without a slot the passes take the blit samplers, looked up at this point as they always were
    uint32_t si = sampler_slot ? *sampler_slot : EnsureBlitSamplers();
    cl_->SetGraphicsRootDescriptorTable(3, Gpu(smp_heap_.Get(), si, smp_inc_));
    cl_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl_->DrawInstanced(3, 1, 0, 0);
}

void D3D12Backend::Blit(ID3D12Resource* src, DXGI_FORMAT fmt, const float uvrect[4], const BlitOptions& o) {
    uint32_t slot = AllocSrvSlots(2);
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = fmt;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    dev_->CreateShaderResourceView(src, &sv, Cpu(srv_heap_.Get(), slot, srv_inc_));
    sv.Format = kBgra;
    dev_->CreateShaderResourceView(lut_.Get(), &sv, Cpu(srv_heap_.Get(), slot + 1, srv_inc_));
    uint32_t si = EnsureBlitSamplers();
    Alloc cb = Upload(256, 256);
    float c[8] = {uvrect[0], uvrect[1], uvrect[2], uvrect[3],
                  o.gamma ? 1.0f : 0.0f, o.alpha ? 1.0f : 0.0f, float(o.taps), o.mul};
    std::memcpy(cb.cpu, c, sizeof(c));
    DrawFullScreen(EnsureBlitPipeline(o.rtv, o.over), cb.gpu, slot, si);
}

// Hash includes source, entry point and profile. Rotate the directory when
// the D3DCompile flags change. Failed reads always fall back to compilation.
static std::filesystem::path ShaderPath(uint64_t hash) {
    static const auto dir = [] {
        auto path = app::ExeDir() / "shader_cache" / "dxbc-o1-v1";
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
        return ec ? std::filesystem::path{} : path;
    }();
    if (dir.empty()) return {};
    char name[32];
    std::snprintf(name, sizeof(name), "%016llx.bin", (unsigned long long)hash);
    return dir / name;
}
static bool ReadShader(const std::filesystem::path& path, uint64_t hash, ComPtr<ID3DBlob>& code) {
    if (path.empty()) return false;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return false;
    std::streamoff len = file.tellg();
    if (len < 40 || len > 4*1024*1024) return false;
    file.seekg(0);
    uint64_t digest;
    ComPtr<ID3DBlob> blob;
    const auto n = size_t(len)-sizeof(digest);
    if (!file.read(reinterpret_cast<char*>(&digest),sizeof(digest)) || FAILED(D3DCreateBlob(n,&blob))) return false;
    auto bytes = static_cast<char*>(blob->GetBufferPointer());
    if (!file.read(bytes,n) || std::memcmp(bytes,"DXBC",4) || Hash(bytes,n,hash)!=digest) return false;
    code = std::move(blob);
    return true;
}
static void WriteShader(const std::filesystem::path& path, uint64_t hash, ID3DBlob* code) {
    if (path.empty()) return;
    auto temp=path;
    temp += "." + std::to_string(GetCurrentProcessId()) + ".tmp";
    std::ofstream file(temp,std::ios::binary|std::ios::trunc);
    if (!file) return;
    auto bytes=static_cast<const char*>(code->GetBufferPointer());
    auto n=code->GetBufferSize();
    auto digest=Hash(bytes,n,hash);
    file.write(reinterpret_cast<const char*>(&digest),sizeof(digest));
    file.write(bytes,n);
    file.close();
    if (!file || !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING))
        DeleteFileW(temp.c_str());
}

// Pass definitions are built offline with the same shader model and entry points as
// the capture. A missing key remains visible to the audit, including the second
// (positive) half of a signed additive draw.
#ifdef MC3_NATIVE_SHADERS
ID3DBlob* D3D12Backend::UseNativeProgram(const NativeShader& program) {
    auto existing = blobs_.find(program.source);
    if (existing != blobs_.end()) return existing->second.Get();
    ComPtr<ID3DBlob> code;
    if (!program || FAILED(D3DCreateBlob(program.size, &code))) return nullptr;
    std::memcpy(code->GetBufferPointer(), program.data, program.size);
    blobs_.emplace(program.source, code);
    return code.Get();
}
#endif

ID3DBlob* D3D12Backend::Compile(const std::string& src, const char* entry, const char* profile, uint64_t& hash) {
    // one source can hold several entry points
    uint64_t profile_seed = Hash(profile, std::strlen(profile));
    uint64_t entry_seed = Hash(entry, std::strlen(entry), profile_seed);
    hash = Hash(src.data(), src.size(), entry_seed);
    auto it = blobs_.find(hash);
    if (it != blobs_.end()) return it->second.Get();
#ifdef MC3_NATIVE_SHADERS
    if (!audit_.reference) {
        if (NativeShader program = FindNativeShaderBySource(hash)) {
            if (auto* bytecode = UseNativeProgram(program)) return bytecode;
        }
    }
#endif
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> err;
    PerfScope perf_compile{g_perf.compile};
    const auto path=mc3::shaderCache ? ShaderPath(hash) : std::filesystem::path{};
    if (ReadShader(path,hash,code)) {
        blobs_[hash]=code;
        return code.Get();
    }
    g_perf.shaders++;
    if (audit_.enabled) ++audit_.count.newCompiles;
    HRESULT hr = D3DCompile(src.data(), src.size(), nullptr, nullptr, nullptr, entry, profile,
                            D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &code, &err);
    if (FAILED(hr)) {
        LOGE("d3d12: %s compile failed: %s", profile, err ? static_cast<const char*>(err->GetBufferPointer()) : "?");
        LOGE("%s", src.c_str());
        blobs_[hash] = nullptr;
        return nullptr;
    }
    WriteShader(path,hash,code.Get());
    blobs_[hash] = code;
    return code.Get();
}

// a full screen pass's pipeline: solid, no culling, one target, writing all channels; callers set the blend
D3D12_GRAPHICS_PIPELINE_STATE_DESC D3D12Backend::FullScreenPipelineDesc(ID3DBlob* vs, ID3DBlob* ps,
                                                                        DXGI_FORMAT rtv) const {
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root_.Get();
    d.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    d.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = rtv;
    d.SampleDesc.Count = 1;
    return d;
}

ID3D12PipelineState* D3D12Backend::EnsureBlitPipeline(DXGI_FORMAT rtv, bool over) {
    auto& pso = blit_psos_[uint64_t(rtv) | uint64_t(over) << 32];
    if (pso) return pso.Get();
    uint64_t h;
    ID3DBlob* vs = Compile(kBlitHlsl, "vs", "vs_5_0", h);
    ID3DBlob* ps = Compile(kBlitHlsl, "psmain", "ps_5_0", h);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = FullScreenPipelineDesc(vs, ps, rtv);
    if (over) {
        auto& blend = d.BlendState.RenderTarget[0];
        // premultiplied colour, the target keeps its alpha
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_ONE;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
        blend.DestBlendAlpha = D3D12_BLEND_ONE;
        blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    }
    dev_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso));
    return pso.Get();
}

// Pass's pipeline for the shader, kept in blit_psos_; null when it can't be made
ID3D12PipelineState* D3D12Backend::EnsurePassPipeline(const char* hlsl, const char* entry, DXGI_FORMAT rtv,
                                                      float blend) {
    uint64_t seed = uint64_t(rtv) << 1 | (blend >= 0 ? 1 : 0);
    uint64_t source_seed = Hash(hlsl, std::strlen(hlsl), seed);
    auto& pso = blit_psos_[Hash(entry, std::strlen(entry), source_seed)];
    if (pso) return pso.Get();
    uint64_t h;
    ID3DBlob* vs = Compile(hlsl, "vs", "vs_5_0", h);
    ID3DBlob* ps = Compile(hlsl, entry, "ps_5_0", h);
    if (!vs || !ps) return nullptr;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = FullScreenPipelineDesc(vs, ps, rtv);
    if (blend >= 0) {
        auto& b = d.BlendState.RenderTarget[0];
        b.BlendEnable = TRUE;
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_BLEND_FACTOR;
        b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_INV_BLEND_FACTOR;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    }
    if (FAILED(dev_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)))) return nullptr;
    return pso.Get();
}

void D3D12Backend::Pass(const char* hlsl, const char* entry, DXGI_FORMAT rtv, D3D12_CPU_DESCRIPTOR_HANDLE rh,
                        uint32_t w, uint32_t h, ID3D12Resource* const src[3], const DXGI_FORMAT fmt[3],
                        const float p[8], float blend) {
    ID3D12PipelineState* pso = EnsurePassPipeline(hlsl, entry, rtv, blend);
    if (!pso) return;
    uint32_t slot = AllocSrvSlots(4);
    for (int i = 0; i < 4; i++) {
        D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = i < 3 && src[i] ? fmt[i] : kBgra;
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        sv.Texture2D.MipLevels = 1;
        dev_->CreateShaderResourceView(i < 3 ? src[i] : nullptr, &sv, Cpu(srv_heap_.Get(), slot + i, srv_inc_));
    }
    Alloc cb = Upload(256, 256);
    std::memcpy(cb.cpu, p, 8 * sizeof(float));
    cl_->OMSetRenderTargets(1, &rh, FALSE, nullptr);
    SetFullViewport(w, h);
    if (blend >= 0) {
        float f[4] = {blend, blend, blend, blend};
        cl_->OMSetBlendFactor(f);
        binds_ = {};
    }
    DrawFullScreen(pso, cb.gpu, slot);
    bound_rt_ = bound_ds_ = nullptr;
}

// a copy of the target to read while drawing to it
ID3D12Resource* D3D12Backend::Feedback(Target& t) {
    if (!t.fb) {
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC td = t.res->GetDesc();
        td.Flags = D3D12_RESOURCE_FLAG_NONE;
        t.fb_state = D3D12_RESOURCE_STATE_COPY_DEST;
        if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, t.fb_state, nullptr,
                                                 IID_PPV_ARGS(&t.fb)))) {
            return nullptr;
        }
    }
    Transition(t.res.Get(), t.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Transition(t.fb.Get(), t.fb_state, D3D12_RESOURCE_STATE_COPY_DEST);
    cl_->CopyResource(t.fb.Get(), t.res.Get());
    Transition(t.fb.Get(), t.fb_state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return t.fb.Get();
}

// the key's vertex attributes, ATTR0 to ATTR15 in register order; returns how many
uint32_t FillInputLayout(const PsoKey& k, D3D12_INPUT_ELEMENT_DESC el[16]) {
    uint32_t n = 0;
    for (uint32_t r = 0; r < 16; r++) {
        if (!((k.regs >> r) & 1)) continue;
        uint32_t e = k.elements[r];
        el[n++] = {"ATTR", r, DXGI_FORMAT(e & 0xFF), (e >> 8) & 0xFF, e >> 16,
                   D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
    }
    return n;
}

D3D12_PRIMITIVE_TOPOLOGY_TYPE TopologyType(uint32_t topo) {
    switch (topo) {
        case 0: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
        case 1: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
        default: return D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    }
}

// a D3DCMP test on reversed depth: less and greater trade places
D3D12_COMPARISON_FUNC ReversedCmp(uint32_t v) {
    static const uint8_t mirror[8] = {0, 4, 2, 6, 1, 5, 3, 7};
    return D3D12_COMPARISON_FUNC(mirror[Cmp(v) - 1] + 1);
}

void FillDepthStencilDesc(const PsoKey& k, D3D12_DEPTH_STENCIL_DESC& ds) {
    ds.DepthEnable = k.zen;
    ds.DepthWriteMask = k.zwrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    ds.DepthFunc = ReversedCmp(k.zfunc);
    ds.StencilEnable = k.sten;
    ds.StencilReadMask = UINT8(k.smask);
    ds.StencilWriteMask = UINT8(k.swmask);
    D3D12_DEPTH_STENCILOP_DESC so{StencilOp(k.sfail), StencilOp(k.szfail), StencilOp(k.spass), Cmp(k.sfunc)};
    ds.FrontFace = ds.BackFace = so;
}

// everything of the pipeline but its input layout
void D3D12Backend::FillPipelineDesc(const PsoKey& k, ID3DBlob* vs, ID3DBlob* ps,
                                    D3D12_GRAPHICS_PIPELINE_STATE_DESC& d) const {
    d.pRootSignature = root_.Get();
    d.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    d.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    auto& b = d.BlendState.RenderTarget[0];
    b.BlendEnable = k.blend;
    b.SrcBlend = Blend(k.src, false);
    b.DestBlend = Blend(k.dst, false);
    b.BlendOp = BlendOp(k.op);
    b.SrcBlendAlpha = Blend(k.src, true);
    b.DestBlendAlpha = Blend(k.dst, true);
    b.BlendOpAlpha = BlendOp(k.op);
    b.RenderTargetWriteMask = UINT8(k.wmask);
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = k.fill == kFillWireframe ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = k.cull ? D3D12_CULL_MODE_BACK : D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = k.ccw;
    d.RasterizerState.DepthBias = k.zbias;
    d.RasterizerState.SlopeScaledDepthBias = k.zslope;
    d.RasterizerState.DepthClipEnable = TRUE;
    FillDepthStencilDesc(k, d.DepthStencilState);
    d.PrimitiveTopologyType = TopologyType(k.topo);
    d.NumRenderTargets = k.has_rt ? 1 : 0;
    d.RTVFormats[0] = k.has_rt ? DXGI_FORMAT(k.rtfmt) : DXGI_FORMAT_UNKNOWN;
    d.DSVFormat = k.has_ds ? kDepthFormat : DXGI_FORMAT_UNKNOWN;
    d.SampleDesc.Count = 1;
}

// a point is drawn as its whole console pixel, or a sprite as its square, by a geometry shader, solid, front facing
// and never culled
void D3D12Backend::ExpandPoints(D3D12_GRAPHICS_PIPELINE_STATE_DESC& d, bool sprite) {
    uint64_t hash;
    ID3DBlob* gs = Compile(sprite ? SpriteHlsl() : PointHlsl(), "main", "gs_5_0", hash);
    if (!gs) return;
    d.GS = {gs->GetBufferPointer(), gs->GetBufferSize()};
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.FrontCounterClockwise = FALSE;
}

float D3D12Backend::TargetScale() const {
    const Target* t = bound_rt_ ? bound_rt_ : bound_ds_;
    if (!t || !t->gw) return 1;
    return float(t->w) / float(t->gw);
}

ID3D12PipelineState* D3D12Backend::EnsurePipeline(const PsoKey& k, ID3DBlob* vs, ID3DBlob* ps, bool writeSurface) {
#ifdef MC3_NATIVE_SHADERS
    if (lastPipelineWritesSurface_ != writeSurface) lastPipeline_ = nullptr;
    lastPipelineWritesSurface_ = writeSurface;
#endif
    if (lastPipeline_ && !std::memcmp(&k, &lastPipelineKey_, sizeof(k))) return lastPipeline_;
    std::memcpy(&lastPipelineKey_, &k, sizeof(k));
    uint64_t h = Hash(&k, sizeof(k));
    if (writeSurface) h ^= 0x712cca3b45e87a1dULL;
    auto it = psos_.find(h);
    if (it != psos_.end()) return lastPipeline_ = it->second.Get();
    D3D12_INPUT_ELEMENT_DESC el[16];
    uint32_t n = FillInputLayout(k, el);
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.InputLayout = {el, n};
    FillPipelineDesc(k, vs, ps, d);
#ifdef MC3_NATIVE_SHADERS
    if (writeSurface) {
        d.NumRenderTargets = 4;
        d.RTVFormats[1] = kLightFormat;
        d.RTVFormats[2] = kReflectanceFormat;
        d.RTVFormats[3] = kReflectanceFormat;
        d.BlendState.IndependentBlendEnable = TRUE;
        auto& surface = d.BlendState.RenderTarget[1];
        surface = d.BlendState.RenderTarget[0];
        surface.BlendEnable = FALSE;
        surface.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        d.BlendState.RenderTarget[2] = surface;
        d.BlendState.RenderTarget[3] = surface;
    }
#endif
    if (k.topo == uint32_t(Topology::Points)) ExpandPoints(d, k.sprite);
    ComPtr<ID3D12PipelineState> pso;
    g_perf.psos++;
    if (FAILED(dev_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)))) LOGE("d3d12: pipeline creation failed");
    psos_[h] = pso;
    return lastPipeline_ = pso.Get();
}

template <class Input>
ID3D12Resource* D3D12Backend::BindTargetTexture(const Input& s, int stage, const TextureDesc& d, Target& t, bool box,
                                                DrawTextures& stages) {
    TexInfo& info = stages.info[stage];
    D3D12_SHADER_RESOURCE_VIEW_DESC& sv = stages.sv[stage];
    if (&t == draw_ds_) return nullptr;
    bool feedback = &t == draw_rt_;
    stages.rt[stage] = true;
    info.flags |= kTexTarget;
    if (!t.depth && LatchCpuWrite(t)) {
        if constexpr (kPacket<Input>) {
            UploadTarget(t, CaptureNativeSurface(s.images[size_t(stage)]));
        } else {
            Surface su;
            su.header = s.textures[size_t(stage)];
            UploadTarget(t, su);
        }
    }
    info.kind = kTex2D;
    // a pass shrinking it averages each tap over a console texel, else upscaled taps skip texels and ghost
    Target* rt = FindTarget(s.rt, false);
    float k = float(t.w) / (t.gw * stages.k[stage]);
    if (!t.depth && box && k > kUpscaledMin && rt && rt != &t && (t.gw > rt->gw || t.gh > rt->gh)) {
        stages.wide[stage] = k;
        info.flags |= kTexWide;
    }
    if (ext_) ext_->Sampled(d, &t, 0, info);
    sv.Format = t.depth ? kDepthRead : t.fmt;
    // the console reads the pixels it is about to overwrite: give the draw a copy
    if (feedback) return Feedback(t);
    Transition(t.res.Get(), t.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (t.depth) info.shadow = ShadowDepthKind(d.format);
    info.kind = kTex2D;
    return t.res.Get();
}

bool SameTexture(const Tex& tx, const TextureDesc& d) {
    return tx.res && tx.d.format == d.format && tx.d.width == d.width && tx.d.height == d.height &&
           tx.d.depth == d.depth && tx.d.levels == d.levels && tx.d.cube == d.cube && tx.d.pitch == d.pitch &&
           tx.d.linear == d.linear;
}

// false when the texture could not be made, its entry dropped
bool D3D12Backend::CreateTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, uint64_t key) {
    g_perf.newtex++;
    if (tx.res) CurrentFrame().garbage.push_back(tx.res);
    tx = Tex{};
    tx.d = d;
    tx.bytes = TotalSize(d);
    tx.fmt = HostFormat(fi.host);
    bool bc = fi.compressed;
    uint32_t w = d.width;
    uint32_t h = d.height;
    tx.levels = d.levels;
    if (bc && ((w & 3) || (h & 3))) {
        w = (w + 3) & ~3u;
        h = (h + 3) & ~3u;
        tx.levels = 1;
    }
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td{};
    td.Dimension = d.depth > 1 ? D3D12_RESOURCE_DIMENSION_TEXTURE3D : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = w;
    td.Height = h;
    td.DepthOrArraySize = UINT16(d.cube ? 6 : d.depth);
    td.MipLevels = UINT16(tx.levels);
    td.Format = tx.fmt;
    td.SampleDesc.Count = 1;
    if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                             IID_PPV_ARGS(&tx.res)))) {
        textures_.erase(key);
        return false;
    }
    return true;
}

void CopyLevelRows(uint8_t* out, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT& fp, UINT rows, UINT64 row_size,
                   std::span<const uint8_t> px, uint32_t pitch) {
    uint32_t slices = fp.Footprint.Depth;
    size_t src_rows = pitch ? px.size() / pitch / std::max(slices, 1u) : 0;
    for (uint32_t z = 0; z < slices; z++) {
        for (uint32_t y = 0; y < rows; y++) {
            uint8_t* dst = out + (size_t(z) * rows + y) * fp.Footprint.RowPitch;
            if (y < src_rows) {
                std::memcpy(dst, &px[(size_t(z) * src_rows + y) * pitch], std::min<size_t>(pitch, row_size));
            } else {
                std::memset(dst, 0, size_t(row_size));
            }
        }
    }
}

void D3D12Backend::UploadTextureLevel(Tex& tx, uint32_t f, uint32_t l, std::span<const uint8_t> px,
                                      uint32_t pitch) {
    D3D12_RESOURCE_DESC rd = tx.res->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
    UINT rows;
    UINT64 row_size;
    UINT64 bytes;
    uint32_t sub = f * tx.levels + l;
    dev_->GetCopyableFootprints(&rd, sub, 1, 0, &fp, &rows, &row_size, &bytes);
    Alloc a = Upload(bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    CopyLevelRows(a.cpu, fp, rows, row_size, px, pitch);
    fp.Offset = a.off;
    D3D12_TEXTURE_COPY_LOCATION dl{tx.res.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    dl.SubresourceIndex = sub;
    D3D12_TEXTURE_COPY_LOCATION sl{a.res, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    sl.PlacedFootprint = fp;
    cl_->CopyTextureRegion(&dl, 0, 0, 0, &sl, nullptr);
}

void D3D12Backend::UploadTexture(Tex& tx, const TextureDesc& d, const FormatInfo& fi, const uint8_t* p,
                                 const uint32_t* colours, bool same) {
    D3D12_RESOURCE_STATES st = same ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COPY_DEST;
    Transition(tx.res.Get(), st, D3D12_RESOURCE_STATE_COPY_DEST);
    uint32_t faces = d.cube ? 6 : 1;
    NativeTextureUpload upload(d, fi, p, colours);
    for (uint32_t f = 0; f < faces; f++) {
        for (uint32_t l = 0; l < tx.levels; l++) {
            const auto rows = upload.level(f, l, ext_ != nullptr || audit_.reference);
            if (audit_.enabled) {
                ++audit_.count.imageLevels[size_t(rows.mode)];
                audit_.uploads << unsigned(d.format) << '\t' << unsigned(rows.mode) << '\t' << d.width
                               << '\t' << d.height << '\t' << d.depth << '\t' << f << '\t' << l << '\t' << rows.pitch << '\n';
            }
            if (ext_) ext_->Decoded(d, fi, f, l, upload.decoded(), rows.pitch, tx.flags);
            UploadTextureLevel(tx, f, l, rows.bytes, rows.pitch);
        }
    }
    Transition(tx.res.Get(), st, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

void FillTextureView(const Tex& tx, const TextureDesc& d, D3D12_SHADER_RESOURCE_VIEW_DESC& sv) {
    sv.Format = tx.fmt;
    if (d.cube) {
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        sv.TextureCube.MipLevels = tx.levels;
    } else if (d.depth > 1) {
        sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
        sv.Texture3D.MipLevels = tx.levels;
    } else {
        sv.Texture2D.MipLevels = tx.levels;
    }
}

// a texture in guest memory: made again when its layout changed, uploaded again when its bytes did
ID3D12Resource* D3D12Backend::BindGuestTexture(const StagePalette* palette, int stage, const TextureDesc& d, const FormatInfo& fi,
                                               DrawTextures& stages) {
    TexInfo& info = stages.info[stage];
    const auto paletteHash = palette ? palette->hash : 0;
    const uint64_t key = (palette ? uint64_t(palette->va) << 32 : 0) | d.data;
    const uint32_t* colours = palette && palette->va ? palette->colours : nullptr;
    Tex& tx = textures_[key];
    const bool same = SameTexture(tx, d);
    if (!same && !CreateTexture(tx, d, fi, key)) return nullptr;
    const uint32_t total = tx.bytes;
    // Preserve the once-per-frame sample for stores without a lock.
    // A lock through an alias or a palette change also invalidates within the frame.
    const bool written = tx.writes.changed(d.data, total);
    const bool paletteChanged = tx.palette != paletteHash;
    if (tx.frame != presents_ + 1 || !same || written || paletteChanged) {
        tx.frame = presents_ + 1;
        tx.palette = paletteHash;
        const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
        uint64_t sig;
        { PerfScope check{g_perf.sig}; sig = MemSig(d.data, total); }
        if (sig != tx.sig || !same || written || paletteChanged) {
            PerfScope perf_up{g_perf.texup};
            g_perf.texups++;
            g_perf.texup_bytes += total;
            tx.sig = sig;
            // Stable material identity, independent of the current level's
            // allocation order. Use the complete first mip and the P8 palette.
            tx.materialImageValid = false;
            tx.hudIndices = 0;
            UploadTexture(tx, d, fi, p, colours, same);
            tx.pack_gen = 0;
        }
    }
    if (tx.pack_gen != texturedumper::Generation()) LatchPackKey(tx, d, fi, colours);
    if (tx.pack_key) LatchPackImage(tx);
#ifdef MC3_NATIVE_SHADERS
    const bool needMaterialImage = remasterFrame_ || cap_.file || audit_.lampTimeline;
#else
    const bool needMaterialImage = cap_.file != nullptr;
#endif
    if (needMaterialImage) {
        if (!tx.materialImageValid) {
            tx.materialImage = Hash(kernel::HostPtr(d.data), LevelSize(d,0), paletteHash);
            tx.materialImageValid = true;
        }
        stages.materialImages[stage] = tx.materialImage;
    }
#ifdef MC3_NATIVE_SHADERS
    if (stage == 0 && remasterFrame_) {
        stages.hudOverride = tx.swap != nullptr;
        if (d.format == 0x0B && d.width == d.height && (d.width == 128 || d.width == 256)) {
            if (!tx.hudIndices) tx.hudIndices = Hash(kernel::HostPtr(d.data), LevelSize(d,0), 0);
            stages.hudIndices = tx.hudIndices;
        }
    }
#endif
    const Tex& drawn = tx.swap ? *tx.swap : tx;
    FillTextureView(drawn, d, stages.sv[stage]);
    if (fi.depth) info.shadow = ShadowDepthKind(d.format);
    if (ext_) ext_->Sampled(d, nullptr, tx.flags, info);
    return drawn.res.Get();
}

// after new bytes or a texture setting change: the name the pack and the dumps know the bytes by
void D3D12Backend::LatchPackKey(Tex& tx, const TextureDesc& d, const FormatInfo& fi, const uint32_t* colours) {
    const uint8_t* p = static_cast<const uint8_t*>(kernel::HostPtr(d.data));
    tx.pack_gen = texturedumper::Generation();
    tx.swap = nullptr;
    uint64_t key = texturedumper::Key(d, fi, p, colours);
    texturedumper::Dump(key, d, p, colours);
    // dumping alone keys the bytes too: the pack image is not drawn then
    tx.pack_key = texturedumper::Replacing() ? key : 0;
}

// the pack image for tx's bytes once it has loaded; textures with the same bytes share its GPU copy
void D3D12Backend::LatchPackImage(Tex& tx) {
    auto it = pack_textures_.find(tx.pack_key);
    if (it == pack_textures_.end()) {
        texturedumper::Image img;
        texturedumper::Lookup got = texturedumper::Take(tx.pack_key, img);
        if (got == texturedumper::Lookup::Loading) return;
        if (got == texturedumper::Lookup::None) {
            tx.pack_key = 0;
            return;
        }
        it = pack_textures_.emplace(tx.pack_key, Tex{}).first;
        CreatePackTexture(it->second, img);
    }
    if (it->second.res) tx.swap = &it->second;
    tx.pack_key = 0;
}

void D3D12Backend::CreatePackTexture(Tex& r, const texturedumper::Image& img) {
    r.fmt = img.format;
    r.levels = uint32_t(img.levels.size());
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = Texture2DDesc(r.fmt, img.width, img.height);
    td.MipLevels = UINT16(r.levels);
    if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                             IID_PPV_ARGS(&r.res)))) {
        LOGE("texture pack: a %ux%u image could not be made", img.width, img.height);
        return;
    }
    for (uint32_t l = 0; l < r.levels; l++) UploadTextureLevel(r, 0, l, img.levels[l].px, img.levels[l].pitch);
    D3D12_RESOURCE_STATES st = D3D12_RESOURCE_STATE_COPY_DEST;
    Transition(r.res.Get(), st, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

// the pack's files changed: each image is made again when next drawn; Generation moved on, so every texture lets
// go of its old copy before it draws
void D3D12Backend::ReleasePackTextures() {
    for (auto& entry : pack_textures_) CurrentFrame().garbage.push_back(entry.second.res);
    pack_textures_.clear();
}

template <class Input>
ID3D12Resource* D3D12Backend::BindTexture(const Input& s, int stage, DrawTextures& stages) {
    TexInfo& info = stages.info[stage];
    D3D12_SHADER_RESOURCE_VIEW_DESC& sv = stages.sv[stage];
    info = {};
    sv = {};
    stages.rt[stage] = false;
    stages.k[stage] = 1;
    stages.wide[stage] = 0;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sv.Texture2D.MipLevels = 1;
    const auto& image = [&]() -> const NativeTextureBinding& {
        if constexpr (kPacket<Input>) return s.images[size_t(stage)];
        else return stages.images.resolve(size_t(stage), s.textures[size_t(stage)], ext_ != nullptr);
    }();
    if (!image) return nullptr;
    const auto& d = image.desc;
    const auto& fi = *image.format;
    info.kind = TextureKind(d);
    info.rect = d.linear;

    // rendered by the GPU: sample the target itself; DXT data loaded over a target's memory is not it
    uint64_t alt = 0;
    bool box = true;
    if (ext_) ext_->Sample(d.data, fi.depth, stage, alt, stages.k[stage], box);
    // Block-compressed, cube and volume images cannot be backed by a
    // framebuffer here. Avoid forming a target key and probing the map.
    if (!d.cube && d.depth == 1 && !fi.compressed) {
        auto target = targets_.find(SizedTargetKey(d.data, fi.depth, d.width, d.height) | alt);
        if (target != targets_.end())
            return BindTargetTexture(s, stage, d, target->second, box, stages);
    }
    if constexpr (kPacket<Input>) {
        return BindGuestTexture(s.palettes[size_t(stage)].get(), stage, d, fi, stages);
    } else {
        std::optional<StagePalette> palette;
        if (d.format == 0x0B && s.palettes[size_t(stage)]) {
            palette.emplace();
            ReadStagePalette(s, stage, d, *palette);
        }
        return BindGuestTexture(palette ? &*palette : nullptr, stage, d, fi, stages);
    }
}

D3D12_SAMPLER_DESC StageSampler(const State& s, int i, const DrawTextures& stages, bool clamp, bool fixed,
                                uint32_t aniso) {
    D3D12_SAMPLER_DESC sd = {};
    const auto& t = s.tss[size_t(i)];
    uint32_t mag = t[kTssMagFilter];
    uint32_t min = t[kTssMinFilter];
    uint32_t mip = t[kTssMipFilter];
    auto lin = [](uint32_t f) { return f >= kTexfLinear; };
    D3D12_FILTER_TYPE fmin = lin(min) ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    D3D12_FILTER_TYPE fmag = lin(mag) ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    D3D12_FILTER_TYPE fmip = mip == kTexfLinear ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    sd.Filter = D3D12_FILTER(fmin << 4 | fmag << 2 | fmip);
    bool anisotropic = min == kTexfAnisotropic || mag == kTexfAnisotropic;
    uint32_t an = anisotropic ? std::max<uint32_t>(t[kTssMaxAnisotropy], 1) : 1;
    // forced only where the title filters across mip levels and the texture has them
    if (aniso && lin(min) && mip && stages.sv[i].Texture2D.MipLevels > 1 && !stages.info[i].shadow) an = aniso;
    if (an > 1) {
        sd.Filter = D3D12_FILTER_ANISOTROPIC;
        sd.MaxAnisotropy = std::min<uint32_t>(an, 16);
    }
    // clamp: the draw's coordinates all lie in 0..1 (UnitTexcoords), so wrap is read as clamp, unless the fixed
    // function moves this stage's out of that range with a texture matrix or generates them
    if (fixed && ((t[kTssTexCoordIndex] >> 16 & 7) || (t[kTssTextureTransformFlags] & 7))) clamp = false;
    sd.AddressU = Address(clamp && t[kTssAddressU] == kTaddressWrap ? kTaddressClamp : t[kTssAddressU]);
    sd.AddressV = Address(clamp && t[kTssAddressV] == kTaddressWrap ? kTaddressClamp : t[kTssAddressV]);
    sd.AddressW = Address(t[kTssAddressW]);
    // the title can ask past the range the hardware takes
    sd.MipLODBias = std::clamp(Bits(t[kTssMipLodBias]), D3D12_MIP_LOD_BIAS_MIN, D3D12_MIP_LOD_BIAS_MAX);
    sd.MinLOD = float(t[kTssMaxMipLevel]);
    if(mip && stages.sv[i].Texture2D.MipLevels>1 && !stages.info[i].shadow){
        if(!mc3::texture)sd.MinLOD=std::max(sd.MinLOD,1.f);
        if(mc3::texture==2)sd.MipLODBias=std::max(-16.f,sd.MipLODBias-.5f);
    }
    sd.MaxLOD = mip ? D3D12_FLOAT32_MAX : sd.MinLOD;
    Color(t[kTssBorderColor], sd.BorderColor);
    if (stages.info[i].shadow) {
        // the console tests texel OP r, D3D12 tests r OP texel; with both reversed (g_reversed_depth) it is the same OP
        sd.Filter = lin(min) || lin(mag) ? D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT
                                         : D3D12_FILTER_COMPARISON_MIN_MAG_MIP_POINT;
        sd.ComparisonFunc = Cmp(s.rs[kRsShadowFunc]);
        sd.MaxAnisotropy = 0;
    }
    return sd;
}

template <class Input>
uint32_t D3D12Backend::EnsureStageSamplers(const Input& s, const DrawTextures& stages, bool clamp, bool fixed) {
    D3D12_SAMPLER_DESC sd[4];
    if constexpr (kPacket<Input>) {
        for (int i = 0; i < 4; ++i) {
            sd[i] = ResolveNativeSampler(s.samplers, i, stages.info[i], stages.sv[i].Texture2D.MipLevels,
                                         clamp, fixed, s.anisotropy);
            if (s.comparison)
                audit_.Check("sampler", sd[i], StageSampler(*s.comparison, i, stages, clamp, fixed, s.anisotropy));
        }
    } else {
        for (int i = 0; i < 4; ++i) sd[i] = StageSampler(s, i, stages, clamp, fixed, app::Get().aniso);
    }
    if (lastSamplerSlot_ != UINT32_MAX && std::memcmp(lastSamplers_, sd, sizeof(sd)) == 0)
        return lastSamplerSlot_;
    std::memcpy(lastSamplers_, sd, sizeof(sd));
    uint64_t key = Hash(sd, sizeof(sd));
    auto it = samplers_.find(key);
    if (it != samplers_.end()) return lastSamplerSlot_ = it->second;
    if (smp_used_ + 4 > kSamplerCount) {
        samplers_.clear(); lastSamplerSlot_ = UINT32_MAX;
        smp_used_ = 0;
    }
    uint32_t base = smp_used_;
    smp_used_ += 4;
    for (int i = 0; i < 4; i++) dev_->CreateSampler(&sd[i], Cpu(smp_heap_.Get(), base + i, smp_inc_));
    samplers_[key] = base;
    return lastSamplerSlot_ = base;
}

// sets sh.vh and sh.vs_code, compiling the shader on a cache miss
template <class Input>
void D3D12Backend::EnsureVertexShader(const Input& s, const Assembled& a, DrawShaders& sh) {
    const uint64_t layout = [&] {
        if constexpr (kPacket<Input>) return s.vertex.layoutKey;
        else return NativeVertexLayoutKey(s.vs_handle, a, sh);
    }();
    ProgramBinding& binding = vertexPrograms_[layout];
    if (!binding.code) {
#ifdef MC3_NATIVE_SHADERS
        if (!audit_.reference) {
            NativeShader program = FindNativeVertexShader(layout);
            if (!program && layout != sh.vkey) program = FindNativeVertexShader(sh.vkey);
            if (program) {
                binding = {UseNativeProgram(program), program.source, true};
                if (audit_.enabled) audit_.Shader("vs", sh.vkey, binding.hash, nullptr, layout);
            }
        }
#endif
        if (!binding.code) {
            std::string src;
            if constexpr (kPacket<Input>) src = NativeVertexHlsl(s.vertex, a, sh);
            else src = VertexHlsl(s, a, sh);
            src = ReversedDepthHlsl(std::move(src));
            if (sh.quad) src = QuadHlsl(std::move(src));
            binding.native = false;
            binding.code = Compile(src, "main", "vs_5_0", binding.hash);
            if (audit_.enabled) audit_.Shader("vs", sh.vkey, binding.hash, &src, layout);
        }
    }
    sh.vs_code = binding.code;
    sh.vh = binding.hash;
    if (audit_.enabled) ++(binding.native ? audit_.count.precompiledVS : audit_.count.generatedVS);
}

template <class Input>
bool D3D12Backend::BindStageTexturesAndTargets(const Input& s, DrawTextures& stages) {
    draw_rt_ = bound_rt_;
    draw_ds_ = bound_ds_;
    {
        PerfScope perf_bind{g_perf.bind};
        for (int i = 0; i < 4; i++) stages.res[i] = BindTexture(s, i, stages);
    }
    // textures may have recorded copies that unbound the targets or moved them out of their target states
    if (bound_rt_ != draw_rt_ || bound_ds_ != draw_ds_) return BindTargets(s);
    if (bound_rt_) Transition(bound_rt_->res.Get(), bound_rt_->state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (bound_ds_) Transition(bound_ds_->res.Get(), bound_ds_->state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    return true;
}

// sets sh.ph and sh.ps_code, compiling the shader on a cache miss
void D3D12Backend::EnsurePixelShader(const PixelKey& pk, DrawShaders& sh) {
    ProgramBinding& binding = pixelPrograms_[sh.pkey];
    if (!binding.code) {
#ifdef MC3_NATIVE_SHADERS
        if (!audit_.reference) {
            auto program = FindNativePixelShader(sh.pkey);
            if (!program) program = FindNativeLayerShader(pk);
            if (program) {
                binding = {UseNativeProgram(program), program.source, true};
                if (audit_.enabled) audit_.Shader("ps", sh.pkey, binding.hash);
            }
        }
#endif
        if (!binding.code) {
            const std::string src = PixelHlsl(pk);
            binding.native = false;
            binding.code = Compile(src, "main", "ps_5_0", binding.hash);
            if (audit_.enabled) audit_.Shader("ps", sh.pkey, binding.hash, &src);
        }
    }
    sh.ps_code = binding.code;
    sh.ph = binding.hash;
    if (audit_.enabled) ++(binding.native ? audit_.count.precompiledPS : audit_.count.generatedPS);
}

template <class Input>
void D3D12Backend::BuildPipelineKey(const Input& s, const Assembled& a, uint64_t vh, uint64_t ph, PsoKey& k) {
    if constexpr (kPacket<Input>) ResolveNativeOutput(s, bound_ds_, k);
    else std::memset(&k, 0, sizeof(k));
    k.vs = vh;
    k.ps = ph;
    k.regs = a.regs;
    for (int r = 0; r < 16; r++) {
        if ((a.regs >> r) & 1) {
            const VertexElement& e = a.elements[size_t(r)];
            k.elements[r] = e.format | uint32_t(e.buffer) << 8 | uint32_t(e.offset) << 16;
        }
    }
    k.topo = uint32_t(a.topology);
    k.has_rt = bound_rt_ != nullptr;
    k.has_ds = bound_ds_ != nullptr;
    k.rtfmt = bound_rt_ ? bound_rt_->fmt : 0;
    if constexpr (!kPacket<Input>) {
        KeyBlend(s, k);
        if (k.has_ds) KeyDepthStencil(s, a, bound_ds_, k);
        KeyRasterizer(s, a, k);
    }
}

// a fresh copy of the draw's vertex constants, kept as the last upload
uint8_t* D3D12Backend::UploadVertexConstants(const VertexConstants& constants) {
    if (audit_.enabled) ++audit_.count.vertexUploads;
    Alloc vc = Upload(sizeof(constants), 256);
    std::memcpy(vc.cpu, constants.data(), sizeof(constants));
    std::memcpy(last_vsc_.data(), constants.data(), sizeof(constants));
    last_vsc_gpu_ = vc.gpu;
    return vc.cpu;
}

template <class Input>
void D3D12Backend::UploadConstants(const Input& s, const VertexConstants& constants, const DrawShaders& sh, const PsoKey& k, const DrawTextures& stages,
                                   GuestExtent size, DrawConstants& c) {
    // the extension edits the uploaded copy, so its draws always get their own
    bool same = !ext_ && last_vsc_gpu_ && !std::memcmp(last_vsc_.data(), constants.data(), sizeof(constants));
    uint8_t* vsc = same ? nullptr : UploadVertexConstants(constants);
    if constexpr (kPacket<Input>) {
        ResolveNativeUniforms(s, stages, size, TargetScale(), c);
    } else {
        FillSurfaceConstants(s, size, c);
        // points: host pixels per console pixel, also keeps them off the far edge pull out of screen passes
        if (k.topo == uint32_t(Topology::Points)) c.surf[3] = TargetScale();
        FillFogConstants(s, sh.prog, c);
        FillCombinerConstants(s, c);
        if (ext_) ext_->Constants(reinterpret_cast<float(*)[4]>(vsc), c.ext, bound_rt_, k.blend ? k.src : 1);
        FillDepthConstants(s, sh, k, c);
        bool reads_target = stages.rt[0] || stages.rt[1] || stages.rt[2] || stages.rt[3];
        float rt_shift = reads_target ? RenderTargetShift(s, sh, TargetScale()) : 0.0f;
        FillTextureConstants(s, stages, rt_shift, c, ext_ ? nullptr : &stages.images);
        if (sh.fixed_transform) {
            FillTransformConstants(s, size, c);
            FillLightConstants(s, sh.fk, c);
        }
    }
    if (!last_dc_gpu_ || std::memcmp(&last_dc_, &c, sizeof(c))) {
        if (audit_.enabled) ++audit_.count.constantUploads;
        Alloc dc = Upload(sizeof(DrawConstants), 256);
        std::memcpy(dc.cpu, &c, sizeof(c));
        last_dc_ = c;
        last_dc_gpu_ = dc.gpu;
    }
    auto vertexInputs = last_vsc_gpu_;
#ifdef MC3_NATIVE_SHADERS
    if constexpr (kPacket<Input>)
        if ((writesSurface_ || skyMaterial_) && sh.fixed_transform && s.uniforms.lighting)
            vertexInputs = RoadCoordinates(s.uniforms.lighting->axes, stages.materialImages[0]);
#endif
    if (vertexInputs != binds_.vsc) cl_->SetGraphicsRootConstantBufferView(0, vertexInputs);
    if (last_dc_gpu_ != binds_.dc) cl_->SetGraphicsRootConstantBufferView(1, last_dc_gpu_);
    binds_.vsc = vertexInputs;
    binds_.dc = last_dc_gpu_;
}

void D3D12Backend::CaptureTextures(const State& s, const DrawTextures& stages) {
    for (int i = 0; i < 4; i++) {
        ID3D12Resource* res = stages.res[i];
        const auto image = ext_ ? ResolveNativeTexture(s.textures[size_t(i)]) : stages.images[size_t(i)];
        if (!image) continue;
        const auto& d = image.desc;
        bool tg = targets_.count(SizedTargetKey(d.data, image.format->depth, d.width, d.height));
        fprintf(cap_.file, " | t%d %08X fmt %X %ux%u%s%s", i, d.data, d.format, d.width, d.height,
                tg ? " target" : "", res ? "" : " unbound");
        if (res && !tg && stages.info[i].kind == kTex2D && cap_.seen.insert(d.data).second) {
            cap_tex_.push_back({res, stages.sv[i].Format, d.data, d.width, d.height});
        }
    }
}

D3D12_SRV_DIMENSION NullViewDimension(uint8_t kind) {
    if (kind == kTexCube) return D3D12_SRV_DIMENSION_TEXTURECUBE;
    if (kind == kTex3D) return D3D12_SRV_DIMENSION_TEXTURE3D;
    return D3D12_SRV_DIMENSION_TEXTURE2D;
}

// the first slot of the stages' four views, made only when this frame has not made the same set yet
uint32_t D3D12Backend::EnsureViewSet(const DrawTextures& stages) {
    if (view_sets_frame_ != frame_) {
        view_sets_.clear();
        view_sets_frame_ = frame_;
    }
    uint64_t key = Hash(stages.sv, sizeof(stages.sv), Hash(stages.res, sizeof(stages.res)));
    auto it = view_sets_.find(key);
    if (it != view_sets_.end()) return it->second;
    uint32_t slot = AllocSrvSlots(4);
    for (int i = 0; i < 4; i++) {
        dev_->CreateShaderResourceView(stages.res[i], &stages.sv[i], Cpu(srv_heap_.Get(), slot + i, srv_inc_));
    }
    view_sets_[key] = slot;
    return slot;
}

// a stage without a texture gets a null view of its kind; the samplers read the views after
template <class Input>
void D3D12Backend::SetTextureViewsAndSamplers(const Input& s, const Assembled& a, DrawTextures& stages) {
    for (int i = 0; i < 4; i++) {
        if (stages.res[i]) continue;
        stages.sv[i].ViewDimension = NullViewDimension(stages.info[i].kind);
        stages.sv[i].Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    }
    uint32_t views = EnsureViewSet(stages);
    if (views != binds_.views) cl_->SetGraphicsRootDescriptorTable(2, Gpu(srv_heap_.Get(), views, srv_inc_));
    binds_.views = views;
    bool fixed, wraps;
    if constexpr (kPacket<Input>) {
        fixed = s.vertex.fixed_transform;
        wraps = AnyStageWraps(s.samplers);
    } else {
        fixed = !a.pretransformed && !((s.vs_handle & 1) && s.vs && !s.vs->program.empty());
        wraps = AnyStageWraps(s);
    }
    uint32_t samplers = EnsureStageSamplers(s, stages, wraps && UnitTexcoords(a), fixed);
    if (samplers != binds_.samplers) cl_->SetGraphicsRootDescriptorTable(3, Gpu(smp_heap_.Get(), samplers, smp_inc_));
    binds_.samplers = samplers;
}

// viewport covers the target, the guest viewport is in the shader; scissor clips to it
template <class Input>
void D3D12Backend::SetViewportScissor(const Input& s, uint32_t gw) {
    float W = float(bound_rt_ ? bound_rt_->w : bound_ds_->w);
    float H = float(bound_rt_ ? bound_rt_->h : bound_ds_->h);
    D3D12_VIEWPORT vp{0, 0, W, H, 0, 1};
    D3D12_RECT rect;
    if constexpr (kPacket<Input>) {
        rect = NativeScissor(s, gw, W, H);
        if (s.comparison) audit_.Check("scissor", rect, ViewportScissorRect(*s.comparison, gw, W, H));
    }
    else rect = ViewportScissorRect(s, gw, W, H);
    bool same = binds_.rasterizer && !std::memcmp(&vp, &binds_.viewport, sizeof(vp)) &&
                !std::memcmp(&rect, &binds_.scissor, sizeof(rect));
    if (same) return;
    cl_->RSSetViewports(1, &vp);
    cl_->RSSetScissorRects(1, &rect);
    binds_.rasterizer = true;
    binds_.viewport = vp;
    binds_.scissor = rect;
}

template <class Input>
void D3D12Backend::SetBlendFactorStencilRef(const Input& s) {
    float bf[4];
    uint32_t ref;
    if constexpr (kPacket<Input>) {
        std::memcpy(bf, s.blendFactor, sizeof(bf));
        ref = s.stencilReference;
    } else {
        Color(SimpleState(s, kMBlendColor), bf);
        ref = SimpleState(s, kMStencilRef) & 0xFF;
    }
    if (binds_.output && !std::memcmp(bf, binds_.blend, sizeof(bf)) && ref == binds_.stencil) return;
    cl_->OMSetBlendFactor(bf);
    cl_->OMSetStencilRef(ref);
    binds_.output = true;
    std::memcpy(binds_.blend, bf, sizeof(bf));
    binds_.stencil = ref;
}

D3D12_GPU_VIRTUAL_ADDRESS D3D12Backend::UploadSmallGeometry(const void* data, uint32_t size) {
    // Match bytes from a CPU-side snapshot. Never read the mapped upload
    // heap or assume that a guest address still contains the same vertices.
    if (size >= 16 && size <= smallGeometry_[0].copy.size()) {
        uint32_t prefix;
        std::memcpy(&prefix,static_cast<const uint8_t*>(data)+size-4,sizeof(prefix));
        unsigned slot = ((prefix*0x9E3779B1u)>>26) ^ (size&63u);
        auto& entry = smallGeometry_[slot];
        if (entry.bytes == size && std::memcmp(data,entry.copy.data(),size)==0) {
            reusedGeometryBytes_ += size;
            return entry.gpu;
        }
        auto upload=Upload(size,16);
        std::memcpy(upload.cpu,data,size);
        std::memcpy(entry.copy.data(),data,size);
        entry.bytes=size;
        entry.gpu=upload.gpu;
        return upload.gpu;
    }
    auto upload=Upload(size,16);
    std::memcpy(upload.cpu,data,size);
    return upload.gpu;
}

void D3D12Backend::UploadVertexBuffers(const Assembled& a, D3D12_VERTEX_BUFFER_VIEW* vbv) {
    for (uint32_t i = 0; i < a.buffer_count; i++) {
        const VertexBuffer& b = a.buffers[i];
        vbv[i] = {UploadSmallGeometry(b.src,b.bytes), b.bytes, b.stride};
    }
    cl_->IASetVertexBuffers(0, a.buffer_count, vbv);
}

void D3D12Backend::DrawGeometry(const Assembled& a, const DrawShaders& sh, const PsoKey& k,
                                const VertexConstants& vc, const DrawConstants& dc, uint64_t skip) {
    D3D12_VERTEX_BUFFER_VIEW vbv[16]{};
    D3D12_INDEX_BUFFER_VIEW ibv{};
    UploadVertexBuffers(a, vbv);
    D3D_PRIMITIVE_TOPOLOGY topology = PrimitiveTopology(a);
    if (topology != binds_.topology) cl_->IASetPrimitiveTopology(topology);
    binds_.topology = topology;
    if (a.index_count) {
        uint32_t ibytes = a.index_count * (a.index16 ? 2 : 4);
        ibv = {UploadSmallGeometry(a.index_src,ibytes), ibytes, a.index16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT};
        cl_->IASetIndexBuffer(&ibv);
    }
#ifdef MC3_NATIVE_SHADERS
    if (remasterFrame_ && lighting_.camera && lighting_.boundary.Matches(bound_rt_, bound_ds_)) {
        shadows_.Observe(a, sh, k, vc, dc, lighting_.uniforms.projection, vbv, ibv, last_vsc_gpu_, last_dc_gpu_);
        if (activeReflectionFacade_ >= mc3pc::CityFinish::UpperBlock && lighting_.environment)
            facadeReflections_.Observe(a,dc,lighting_.axes,activeReflectionFacade_,
                                      unsigned(lighting_.environment->city),presents_+1);
    }
#endif
    IssueGeometry(a,skip);
}

void D3D12Backend::IssueGeometry(const Assembled& a, uint64_t skip) {
    if (skip) {
        // A halo batch can also contain neon and traffic lights. Keep
        // every run of unmodified triangles at its original stream offset.
        const uint32_t groups=(a.index_count ? a.index_count : a.draw_count)/6;
        for (uint32_t j=0; j<groups;) {
            if ((skip>>j)&1) { ++j; continue; }
            uint32_t start=j++;
            while (j<groups && !((skip>>j)&1)) ++j;
            if (a.index_count) cl_->DrawIndexedInstanced((j-start)*6,1,start*6,a.base_vertex,0);
            else cl_->DrawInstanced((j-start)*6,1,start*6,0);
        }
        return;
    }
    if (a.index_count) {
        cl_->DrawIndexedInstanced(a.index_count, 1, 0, a.base_vertex, 0);
    } else {
        cl_->DrawInstanced(a.draw_count, 1, 0, 0);
    }
}

// calls the extension's EndDraw on every return from Draw once made
struct DrawEnd {
    Extension* e;
    ~DrawEnd() {
        if (e) e->EndDraw();
    }
};

// Assemble, timed and counted
template <class Input>
bool D3D12Backend::AssembleDraw(const Input& s, uint32_t prim, uint32_t start, uint32_t count,
                                const uint8_t* indices, Assembled& a, const NativeMesh* mesh) {
    bool assembled;
    {
        PerfScope perf_assemble{g_perf.assemble};
        if constexpr (kPacket<Input>) assembled = Assemble(*mesh, indices, a);
        else assembled = mesh ? Assemble(*mesh, indices, a) : Assemble(s, prim, start, count, indices, a);
    }
    g_perf.verts += a.vertex_count;
    g_perf.raw += a.vertices.empty();
    if (audit_.enabled && !assembled) ++audit_.count.rejected;
    return assembled;
}

bool D3D12Backend::EnsureQueries() {
    if (query_counts_) return true;
    D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_OCCLUSION, kQueries, 0};
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd = BufferDesc(uint64_t(kQueries) * sizeof(uint64_t));
    void* p = nullptr;
    bool made = SUCCEEDED(dev_->CreateQueryHeap(&qd, IID_PPV_ARGS(&query_heap_))) &&
                SUCCEEDED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST,
                                                        nullptr, IID_PPV_ARGS(&query_rb_))) &&
                SUCCEEDED(query_rb_->Map(0, nullptr, &p));
    if (!made) {
        LOG_FIRST(1, "d3d12: no occlusion queries, visibility tests stay pending");
        return false;
    }
    query_counts_ = static_cast<const uint64_t*>(p);
    return true;
}

// a draw while the title counts visible pixels gets an occlusion query of its own, kNoQuery otherwise
uint32_t D3D12Backend::BeginCountedDraw(bool enabled) {
    if (!enabled || !EnsureQueries()) return kNoQuery;
    uint32_t query = query_next_++ % kQueries;
    cl_->BeginQuery(query_heap_.Get(), D3D12_QUERY_TYPE_OCCLUSION, query);
    return query;
}

void D3D12Backend::EndCountedDraw(uint32_t query) {
    if (query == kNoQuery) return;
    cl_->EndQuery(query_heap_.Get(), D3D12_QUERY_TYPE_OCCLUSION, query);
    uint64_t at = uint64_t(query) * sizeof(uint64_t);
    cl_->ResolveQueryData(query_heap_.Get(), D3D12_QUERY_TYPE_OCCLUSION, query, 1, query_rb_.Get(), at);
    counted_.push_back({query, SamplesPerPixel()});
}

// the console counts its own pixels: the bound target's scale and multisampling come out
float D3D12Backend::SamplesPerPixel() const {
    const Target* t = bound_rt_ ? bound_rt_ : bound_ds_;
    if (!t || !t->gw || !t->gh) return 1;
    float area = float(t->w) * float(t->h) / (float(t->gw) * float(t->gh));
    return area * float(t->res->GetDesc().SampleDesc.Count);
}

// reports whose draws the GPU has finished, written as the console's GPU writes them: time, count, then 0 for done
void D3D12Backend::DeliverReports() {
    constexpr uint32_t kTime = 0;
    constexpr uint32_t kTimeHigh = 4;
    constexpr uint32_t kCount = 8;
    constexpr uint32_t kStatus = 12;
    uint64_t done = fence_->GetCompletedValue();
    while (!reports_.empty() && reports_.front().fence <= done) {
        const Report& r = reports_.front();
        double pixels = 0;
        for (const Query& q : r.queries) pixels += double(query_counts_[q.index]) / q.samples_per_pixel;
        kernel::W32(r.va + kTime, uint32_t(presents_));
        kernel::W32(r.va + kTimeHigh, 0);
        kernel::W32(r.va + kCount, uint32_t(std::lround(pixels)));
        std::atomic_thread_fence(std::memory_order_release);
        kernel::W32(r.va + kStatus, 0);
        reports_.pop_front();
    }
}

void D3D12Backend::Draw(const State& s, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) {
    DrawImpl(s, s.vsc, prim, start, count, indices, nullptr);
}

void D3D12Backend::DrawMesh(const State& s, const NativeMesh& mesh, const uint8_t* indices) {
    DrawImpl(s, s.vsc, uint32_t(mesh.primitive), mesh.first, mesh.count, indices, &mesh);
}

void D3D12Backend::BeginPacketFrame(bool enabled) {
    packetFrame_ = enabled;
#ifdef MC3_NATIVE_SHADERS
    const bool remaster = enabled && mc3::remaster.load(std::memory_order_acquire);
    solarTime_ = remaster ? mc3::solarSample.load(std::memory_order_relaxed) : 0;
    if (audit_.enabled) {
        if (audit_.count.frames && remasterFrame_ != remaster) {
            ++audit_.count.switches;
            audit_.Counts();
        }
        if (remaster) ++audit_.count.remasterFrames;
    }
    if (remaster || remasterFrame_) ResetLighting(remaster);
    if (!remaster) lastSector_ = nullptr;
    if (solarTime_ && lastSector_) SelectEnvironment(lastSector_);
    if (audit_.enabled) {
        audit_.count.clockSample=solarTime_;
        audit_.count.retiredTrafficShadows=mc3::retiredTrafficShadows.load(std::memory_order_relaxed);
    }
    if (remaster) {
        const auto now=std::chrono::steady_clock::now();
        exposureSeconds_=std::chrono::duration<float>(now-cameraTime_).count();
        cameraTime_=now;
    }
    remasterFrame_ = remaster;
    mc3::nativeExposure.store(remaster,std::memory_order_relaxed);
    if (remaster && !cloudTried_ && !PrepareClouds())
        LOG_FIRST(1, "MC3: optical columns unavailable, keeping clear sky");
    if (remaster && !pavingTried_ && !PreparePaving())
        LOG_FIRST(1, "MC3: procedural material generation unavailable, keeping original road");
#endif
    if (!enabled && !audit_.screen && !cap_.file && g_capture.exchange(false) && CaptureOn()) {
        StartCapture(cap_);
        captureVehicle_ = audit_.vehicle;
        vehicleDraw_ = 0;
    }
}

// Compare the final host state, independently derived from the exact game
// input captured for this draw. This path does not issue GPU commands.
void D3D12Backend::VerifyDraw(const NativeDrawPacket& packet, const Assembled& a,
                              const DrawTextures& stages, const DrawShaders& sh,
                              const VertexConstants& constants, const PixelKey& pixel,
                              const PsoKey& output, const DrawConstants& dc,
                              GuestExtent size, uint32_t count) {
    const auto& original = *packet.comparison;
    // Log one independent sample of each world-matrix layout per frame.
    // These are the constants actually bound, after viewport adjustment.
    if (audit_.captureProjection && size.w == 720 && size.h == 480 && output.zen && output.zwrite &&
        !output.zbias && !output.zslope && sh.fixed_transform) {
        const unsigned group = sh.vh == 0x999DB1D170176611ull ? 0 :
                               sh.vh == 0x9C363A605C7F4AA1ull ? 1 :
                               sh.vh == 0x9D767D58FCC3E03Cull ? 2 : 3;
        if (group < 3 && audit_.lastMatrixFrame[group] != audit_.count.frames + 1) {
            audit_.lastMatrixFrame[group] = audit_.count.frames + 1;
            auto& out = audit_.matrices;
            const auto& vp = packet.viewport;
            out << audit_.count.frames << '\t' << std::hex << sh.vh << '\t' << sh.ph << std::dec
                << '\t' << vp.x << '\t' << vp.y << '\t' << vp.w << '\t' << vp.h << '\t' << vp.min_z << '\t' << vp.max_z;
            for (float v : dc.wv) out << '\t' << v;
            for (float v : dc.wvp) out << '\t' << v;
            for (float v : dc.zparams) out << '\t' << v;
            for (float v : dc.surf) out << '\t' << v;
            for (float v : original.transforms[3]) out << '\t' << v;
            out << '\n';
        }
    }
    ++audit_.count.checks;
    auto reference = ClassifyShaders(original, a, count);
    if (reference.prog) EnsureProgramHash(original);
    reference.vkey = VertexKey(original, a, reference);
    audit_.Check("vertex", sh.vkey, reference.vkey);
    audit_.Check("vertex_constants", constants, original.vsc);
    auto pk = MakePixelKey(original, stages.info);
    pk.quad = reference.quad;
    PsoKey k{};
    BuildPipelineKey(original, a, sh.vh, sh.ph, k);
    k.sprite = reference.sprite;
    if (k.blend && k.src == 1 && k.dst == 1 && (k.op == 0xF005 || k.op == 0xF006)) {
        k.op = k.op == 0xF005 ? 0x8006 : 0x800B;
        pk.signed_part = -1;
    }
    audit_.Check("pixel", pixel, pk);
    audit_.Check("pipeline", output, k);

    DrawConstants c{};
    FillSurfaceConstants(original, size, c);
    if (k.topo == uint32_t(Topology::Points)) c.surf[3] = TargetScale();
    FillFogConstants(original, reference.prog, c);
    FillCombinerConstants(original, c);
    FillDepthConstants(original, reference, k, c);
    bool reads = stages.rt[0] || stages.rt[1] || stages.rt[2] || stages.rt[3];
    float shift = reads ? RenderTargetShift(original, reference, TargetScale()) : 0;
    FillTextureConstants(original, stages, shift, c, &packet.images);
    if (reference.fixed_transform) {
        FillTransformConstants(original, size, c);
        FillLightConstants(original, reference.fk, c);
    }
    audit_.Check("draw_constants", dc, c);
    float blend[4];
    Color(SimpleState(original, kMBlendColor), blend);
    audit_.Check("blend", packet.blendFactor, blend);
    audit_.Check("stencil", packet.stencilReference, SimpleState(original, kMStencilRef) & 255u);
}

#ifdef MC3_NATIVE_SHADERS
// A material can request extra view-space attributes. Pair its vertex and
// pixel programs, leaving coverage, fog, blend and depth with the game.
#include "gpu/mc3/remaster/PavingLibrary.inl"
#include "gpu/mc3/remaster/ShadowAtlas.inl"
#include "gpu/mc3/remaster/Exposure.inl"
#include "gpu/mc3/remaster/GrassDraw.inl"
#include "gpu/mc3/remaster/SceneLighting.inl"
#include "gpu/mc3/remaster/HudAtlas.inl"

ID3D12PipelineState* D3D12Backend::MaterialPipeline(const NativeDrawPacket& packet, const DrawTextures& stages,
                                                   const DrawShaders& sh, const PsoKey& base, uint32_t prim, uint32_t count) {
    if (!bound_rt_ || !bound_ds_ || bound_rt_->gw != 720 || bound_rt_->gh != 480 ||
        !base.zen || base.zfunc != 0x203 || (base.wmask & 7) != 7 || base.sprite) return nullptr;

    mc3pc::MaterialPass pass{};
    pass.vertex = base.vs;
    pass.pixel = base.ps;
    pass.image = stages.materialImages[0];
    pass.secondaryImage = stages.materialImages[1];
    pass.primitive = prim;
    pass.count = count;
    pass.blending = base.blend != 0;
    pass.cull = base.cull;
    pass.mask = base.wmask;
    pass.depthWrite = base.zwrite != 0;
    const bool add = !base.blend || base.op == 0x8006;
    pass.solid = !base.blend || (add && base.src == 1 && base.dst == 0);
    pass.alpha = add && base.blend && base.src == 0x302 && base.dst == 0x303;
    pass.inverseAlpha = add && base.blend && base.src == 0x303 && base.dst == 0x302 &&
                        (packet.uniforms.textureFactor >> 24) == 0;
    if (!pass.solid && !pass.alpha && !pass.inverseAlpha) return nullptr;
    for (size_t t = 0; t < 4; ++t) {
        const auto& image = packet.images[t];
        if (image)
            pass.texture[t] = {image.desc.width, image.desc.height, image.desc.format, stages.rt[t]};
    }
    auto material = mc3pc::SelectMaterial(pass);
    static_assert(uint32_t(mc3pc::Material::CitySurface) == mc3pc::kCitySurfaceProfile);
    if (material == mc3pc::Material::Original && !lighting_.complete &&
        lighting_.boundary.Matches(bound_rt_, bound_ds_) && mc3pc::IsCitySurface(pass, packet, sh, base))
        material = mc3pc::Material::CitySurface;
    if (material == mc3pc::Material::Original) return nullptr;
    if (material == mc3pc::Material::Sky) {
        SelectEnvironment(mc3pc::MatchEnvironmentLighting(pass.image,packet.uniforms.fogColour));
        if (lighting_.environment && audit_.enabled) ++audit_.count.sceneConditions;
        const auto condition = mc3pc::MatchSkyWeather(pass.image);
        if (condition != mc3pc::SkyWeather::Unknown) weather_ = condition;
    }
    const bool paved = material == mc3pc::Material::Asphalt || material == mc3pc::Material::Pavement ||
                       material == mc3pc::Material::Kerb || material == mc3pc::Material::Grass;
    if (paved && !pavingReady_) return nullptr;
    const uint32_t profile = uint32_t(material);
    const auto program = FindNativeMaterialPair(base.vs, base.ps, profile);
    if (program) {
        auto* vs = program.vertex ? UseNativeProgram(program.vertex) : sh.vs_code;
        auto* ps = UseNativeProgram(program.pixel);
        if (vs && ps) {
            PsoKey alternate = base;
            if (program.vertex) alternate.vs = program.vertex.source;
            alternate.ps = program.pixel.source;
            if (auto* pso = EnsurePipeline(alternate, vs, ps, program.gbuffer)) {
                if (!program.gbuffer || PrepareSurface()) {
                    writesSurface_ = program.gbuffer;
                    skyMaterial_ = material == mc3pc::Material::Sky;
                    if ((material == mc3pc::Material::Facade || material == mc3pc::Material::CitySurface) &&
                        pass.solid) {
                        activeReflectionFacade_ = mc3pc::FinishForImage(pass.image);
                        if (material == mc3pc::Material::Facade &&
                            activeReflectionFacade_ == mc3pc::CityFinish::Authored)
                            activeReflectionFacade_ = mc3pc::CityFinish::UnmappedFacade;
                    }
                    if (material == mc3pc::Material::Grass) activeTurf_=mc3pc::TurfForImage(pass.image);
                    if (material == mc3pc::Material::Facade && sh.vh == 0x9C363A605C7F4AA1ull &&
                        sh.ph == 0xF8021E027F189EB0ull) {
                        activePaneLayout_ = mc3pc::FacadeLayout(stages.materialImages[0],stages.materialImages[1]);
                        if (activePaneLayout_ && audit_.enabled) ++audit_.count.roomLayouts;
                    }
                    if (paved || skyMaterial_) {
                        cl_->SetGraphicsRootDescriptorTable(4,Gpu(srv_heap_.Get(),kSrvCount,srv_inc_));
                        if (paved && audit_.enabled) ++audit_.count.pavingDraws;
                    }
                    if (audit_.enabled && profile <= audit_.count.materials.size()) {
                        ++audit_.count.materials[profile - 1];
                        if (material == mc3pc::Material::Asphalt && mc3pc::IsSanDiegoFreeway(pass.image))
                            ++audit_.count.freewayAsphalt;
                        if (material == mc3pc::Material::Water && sh.vh == 0x8B9C7ADC275C8DCFull)
                            ++audit_.count.alternateWater;
                    }
                    return pso;
                }
            }
        }
    }
    if (audit_.enabled) ++audit_.count.failedMaterials;
    LOG_FIRST(4, "d3d12: material %u unavailable for %016llX, using original", profile, base.ps);
    return nullptr;
}
#endif

void D3D12Backend::DrawPacket(const NativeDrawPacket& packet, const VertexConstants& constants,
                              const NativeMesh& mesh, const uint8_t* indices) {
    DrawImpl(packet, constants, uint32_t(mesh.primitive), mesh.first, mesh.count, indices, &mesh);
}

template <class Input>
void D3D12Backend::DrawImpl(const Input& s, const VertexConstants& constants, uint32_t prim, uint32_t start, uint32_t count,
                            const uint8_t* indices, const NativeMesh* mesh) {
    if constexpr (!kPacket<Input>) {
        if (SpriteOnStage3(s, prim)) {
            DrawImpl(SpriteStageZero(s), constants, prim, start, count, indices, mesh);
            return;
        }
    }
    PerfScope perf_draw{g_perf.draw};
    g_perf.draws++;
    if (audit_.enabled) ++audit_.count.requests;
    if (cap_.file) CapStep(s.rt);
    DrawTextures stages;
    if (DepthCopy(s, stages.images)) return;
    DrawEnd draw_end{ext_};
    if constexpr (!kPacket<Input>) {
        if (ext_) ext_->BeginDraw(s);
    }
    Assembled& a = asm_;
    if (!AssembleDraw(s, prim, start, count, indices, a, mesh)) return;
    // past the ring every upload is a buffer of its own: seconds lost on a frame that draws a whole level once
    if (CurrentFrame().used > kUploadSize - kUploadReserve) {
        if (audit_.enabled) ++audit_.count.ringWaits;
        Submit(true);
    }
    DrawShaders sh;
    if constexpr (kPacket<Input>) {
        if (!BindTargets(s)) return;
        sh = ResolveNativeVertexStage(s.vertex);
        EnsureVertexShader(s, a, sh);
    } else {
        sh = ClassifyShaders(s, a, count);
        if (sh.prog) EnsureProgramHash(s);
        sh.vkey = VertexKey(s, a, sh);
        EnsureVertexShader(s, a, sh);
        if (captureVehicle_ && cap_.file && !vehicleDraw_ && sh.prog && prim == 6 &&
            sh.vh == 0x568D91D70F15B58Aull && s.zs.header) {
            if (auto* object = FindTarget(s.rt, false); object && object->gw == 720 && object->gh == 480) {
                CapSave(*object, "vehicle-before");
                vehicleDraw_ = 1;
            }
        }
        if (!BindTargets(s)) return;
        if (ext_ && ext_->Bound(*this, s, bound_rt_, bound_ds_, a.pretransformed) && !BindTargets(s)) return;
    }

    // stage textures, then the pixel shader made for them
    if (!BindStageTexturesAndTargets(s, stages)) return;
#ifdef MC3_NATIVE_SHADERS
    if constexpr (kPacket<Input>) {
        if (remasterFrame_ && mesh && lighting_.boundary.Consume(s, *mesh, bound_rt_, bound_ds_, stages, stages.res[0])) {
            if (audit_.enabled) ++audit_.count.lightBoundaries;
            if (lighting_.camera && lighting_.hasSurface) {
                const bool lit = FinishScene();
                if (audit_.enabled) ++(lit ? audit_.count.litScenes : audit_.count.lightFailures);
                if (!BindTargets(s)) return;
            }
        }
    }
#endif
    PixelKey pk;
    if constexpr (kPacket<Input>) pk = ResolveNativePixelStage(s.pixel, stages.info);
    else pk = MakePixelKey(s, stages.info);
    pk.quad = sh.quad;
    // Signed one/one accumulation into a UNORM surface. Split the source so
    // negative contributions survive the clamp before fixed-function blending.
    uint32_t eq;
    bool additive;
    if constexpr (kPacket<Input>) {
        eq = s.pipeline.op;
        additive = s.pipeline.blend && s.pipeline.src == 1 && s.pipeline.dst == 1;
    } else {
        eq = SimpleState(s, kMBlendOp);
        additive = SimpleState(s, kMBlendEnable) && SimpleState(s, kMSrcBlend) == 1 && SimpleState(s, kMDestBlend) == 1;
    }
    const bool signedBlend = additive && (eq == 0xF005 || eq == 0xF006);
    if (signedBlend) pk.signed_part = -1;
    sh.pkey = PixelHash(pk);
    EnsurePixelShader(pk, sh);
    if (!sh.vs_code || !sh.ps_code) return;

    // pipeline
    PsoKey k;
    BuildPipelineKey(s, a, sh.vh, sh.ph, k);
    k.sprite = sh.sprite;
    if (signedBlend) k.op = eq == 0xF005 ? 0x8006 : 0x800B;
    ID3D12PipelineState* pso = nullptr;
#ifdef MC3_NATIVE_SHADERS
    writesSurface_ = false;
    activeSurfaceBake_ = 0;
    skyMaterial_ = false;
    activePaneLayout_ = 0;
    activeReflectionFacade_ = mc3pc::CityFinish::Authored;
    activeTurf_=mc3pc::TurfLayout::None;
    if constexpr (kPacket<Input>) {
        if (remasterFrame_ && !signedBlend) {
            pso = MaterialPipeline(s,stages,sh,k,prim,count);
            if (pso && writesSurface_ && BindSurfaceMaps(stages)) {
                if (!BindTargets(s)) return;
                cl_->SetGraphicsRootDescriptorTable(4,Gpu(srv_heap_.Get(),kSrvCount,srv_inc_));
            }
        }
    }
#endif
    if (!pso) pso = EnsurePipeline(k, sh.vs_code, sh.ps_code);
    if (!pso) return;
#ifdef MC3_NATIVE_SHADERS
    if constexpr (kPacket<Input>) {
        if (remasterFrame_ && lighting_.complete &&
            lighting_.boundary.ConsumeLights(bound_rt_, bound_ds_, sh, k, stages.materialImages[0], prim, count,
                mapLamps_.Size() && ((stages.hudIndices && mc3pc::FontSheet(stages.hudIndices)) ||
                    (prim==6 && (sh.vh==0x2FE59A541FEDD8A3ull || sh.vh==0x9D767D58FCC3E03Cull) && !k.zen)))) {
            if (audit_.enabled) ++audit_.count.lightSets;
            if (lighting_.hasSurface || lighting_.lights.Size() || contacts_.Size() || projectors_.Size()) {
                const bool lit = IlluminateStreet(*bound_rt_, *bound_ds_);
                if (audit_.enabled && !lit) ++audit_.count.localFailures;
                if (!BindTargets(s)) return;
            }
        }
    }
#endif
#ifdef MC3_NATIVE_SHADERS
    if constexpr (kPacket<Input>) {
        if (remasterFrame_ && !writesSurface_ && !signedBlend && 
            ((prim == 6 && (sh.vh == 0x2FE59A541FEDD8A3ull || sh.vh == 0x9D767D58FCC3E03Cull)) ||
             (stages.hudIndices && mc3pc::FontSheet(stages.hudIndices)))) {
            PrepareHud(s,sh,stages);
            if (!bound_rt_ && !bound_ds_ && !BindTargets(s)) return;
        }
    }
#endif
    if (ext_) binds_ = {};  // the extension may set anything
    if (pso != binds_.pso) cl_->SetPipelineState(pso);
    binds_.pso = pso;

    // constants
    GuestExtent size;
    SurfaceSize(bound_rt_ ? s.rt : s.zs, size.w, size.h);
    DrawConstants c{};
    UploadConstants(s, constants, sh, k, stages, size, c);
    bool replaced = false;
    uint64_t skippedSprites = 0;
#ifdef MC3_NATIVE_SHADERS
    if constexpr (kPacket<Input>) {
        if (remasterFrame_ && lighting_.camera && !lighting_.localDrawn) {
            const bool main = bound_rt_ && bound_rt_->data == lighting_.boundary.color;
            replaced = projectors_.Observe(a, sh, k, c, stages.materialImages[0], prim, count,
                                           stages.rt[0], main, lighting_.hasSurface);
        }
        if (remasterFrame_ && !lighting_.camera && lighting_.boundary.World(s, bound_rt_, bound_ds_) &&
            mc3pc::ReadSceneProjection(c, lighting_.uniforms.projection)) {
            lighting_.camera = true;
            auto& atmosphere = lighting_.uniforms.atmosphere;
            std::memcpy(atmosphere, c.fog_color, sizeof(float) * 3);
            atmosphere[3] = 1.0f;
            if (audit_.enabled) ++audit_.count.lightCameras;
        }
        if (remasterFrame_ && lighting_.camera && lighting_.boundary.Matches(bound_rt_, bound_ds_)) {
            if (!lighting_.axes.Valid() && s.uniforms.lighting && s.uniforms.lighting->axes.Valid())
                lighting_.axes = s.uniforms.lighting->axes;
            contacts_.Observe(lighting_.uniforms.projection, sh, k, constants, c,
                              stages.materialImages[0], prim, count);
            mc3pc::StreetLight lamp{};
            const auto image = stages.materialImages[0];
            if (mc3pc::IsCarGroundDecal(a,sh,k,c,image,prim,count)) {
                replaced=true;
                if (audit_.enabled) ++audit_.count.retiredCarDecals;
            }
            if (activeTurf_!=mc3pc::TurfLayout::None && writesSurface_ && !lighting_.complete &&
                sh.fixed_transform && lighting_.axes.Valid() &&
                !mc3pc::CollectLawn(grass_,activeTurf_,a,c,lighting_.axes,lighting_.uniforms.projection) &&
                audit_.enabled) ++audit_.count.turfLayouts;
            // The navigation arrow has its own mesh. The player pointer is
            // an oriented triangle. Keep both of the game's draw orders.
            if (!writesSurface_ && !signedBlend && (count == 3 || count == 545)) {
                const auto mark = mc3pc::MatchGpsDraw(a,sh,k,c,image,prim,count);
                if (mark != mc3pc::GpsDraw::None) {
                    const bool pointer = mark == mc3pc::GpsDraw::Pointer;
                    const auto& ink = pointer ? mc3pc::lighting::GpsPointer : mc3pc::lighting::GpsArrow;
                    auto alternate = k;
                    alternate.ps = ink.source;
                    if (pointer) alternate.vs = mc3pc::lighting::GpsPointerVertex.source;
                    auto* vs = pointer ? UseNativeProgram(mc3pc::lighting::GpsPointerVertex) : sh.vs_code;
                    auto* ps = UseNativeProgram(ink);
                    auto* program = vs && ps ? EnsurePipeline(alternate,vs,ps) : nullptr;
                    if (program) {
                        cl_->SetPipelineState(program);
                        binds_.pso = program;
                        if (audit_.enabled) {
                            if (pointer) ++audit_.count.gpsPointers;
                            else ++audit_.count.gpsArrows;
                        }
                    } else if (audit_.enabled) ++audit_.count.hudFailures;
                }
            }
            // The alpha pass also writes Z. Invisible parts of the vinyl
            // carrier must not invalidate the paint sample underneath.
            if (!writesSurface_ && !signedBlend && !replaced &&
                k.zen && k.zwrite && k.blend && k.src==0x302 && k.dst==0x303 &&
                k.op==0x8006 && sh.vh==0xD0F2E656BB8639B4ull && sh.ph==0x3FBC3B199E7EFD50ull) {
                const auto& ink=mc3pc::lighting::PaintDecal;
                auto alt=k;
                alt.ps=ink.source;
                auto* ps=UseNativeProgram(ink);
                auto* program=ps ? EnsurePipeline(alt,sh.vs_code,ps) : nullptr;
                if (program) {
                    cl_->SetPipelineState(program);
                    binds_.pso=program;
                } else if (audit_.enabled) ++audit_.count.failedMaterials;
            }
            uint32_t fixtureProfile = 0;
            if (!lighting_.complete && !writesSurface_ &&
                fixtures_.Observe(a,sh,k,c,image,prim,count,&fixtureProfile)) {
                const auto& fixture = mc3pc::lighting::StreetFixture;
                auto alternate = k;
                alternate.ps = fixture.source;
                auto* ps = UseNativeProgram(fixture);
                auto* program = ps ? EnsurePipeline(alternate,sh.vs_code,ps) : nullptr;
                if (program) {
                    const auto* sky = lighting_.environment;
                    const float glow = sky ? std::clamp(sky->glowIntensity*1.6f,0.f,1.f) : 1.f;
                    const float args[]{float(fixtureProfile),glow,0,0};
                    auto cb=Upload(256,256);
                    std::memcpy(cb.cpu,args,sizeof(args));
                    cl_->SetGraphicsRootConstantBufferView(0,cb.gpu);
                    binds_.vsc=cb.gpu;
                    cl_->SetPipelineState(program);
                    binds_.pso=program;
                    if (audit_.enabled) ++audit_.count.fixtureMeshes;
                } else if (audit_.enabled) ++audit_.count.failedMaterials;
            }
            PrepareMapLamps();
            if (!lighting_.cachedLampMasks && lighting_.axes.Valid()) {
                emission_.PrepareMasks(fixtures_,lighting_.lights,lighting_.axes,lighting_.environment);
                lighting_.cachedLampMasks=true;
            }
            const auto kind = mc3pc::ExtractStreetLight(a, sh, k, c, image, prim, count, lamp);
            if (kind==mc3pc::LightKind::Street && lighting_.hasSurface && mapLamps_.OwnsFixed(lamp)) {
                replaced=true;
                if (audit_.enabled) ++audit_.count.mapLampMasks;
            } else if (kind==mc3pc::LightKind::Street && fixtures_.ConsumeFixedCone(lamp)) {
                replaced=true;
                if (audit_.enabled) {
                    ++audit_.count.replacedSprites;
                    ++audit_.count.matchedFixedCones;
                }
            } else if (kind==mc3pc::LightKind::Street && lighting_.hasSurface && !lighting_.localDrawn) {
                // A verified, downward-facing light strip is enough to place
                // a native cone even when no close fixture mesh is submitted.
                auto fixture=lamp;
                fixture.intensity=.42f;
                replaced=lighting_.lights.AdmitNativeFixed(fixture);
                if (replaced && audit_.enabled) ++audit_.count.nativeFixedCones;
                if (!replaced) lighting_.lights.Add(lamp,kind);
            } else if (kind==mc3pc::LightKind::Street && lighting_.localDrawn) {
                // Some scenes submit the same strip again after lighting.
                // Keep it only if the deferred pass had no native owner.
                replaced=lighting_.lights.ContainsNativeFixed(lamp);
                if (replaced && audit_.enabled) ++audit_.count.nativeFixedCones;
            } else if (kind != mc3pc::LightKind::None && !lighting_.localDrawn) {
                lighting_.lights.Add(lamp,kind);
            }
            if (solarTime_ && lighting_.environment && solar_.lamps<.001f &&
                kind==mc3pc::LightKind::Street) {
                replaced=true;
                if (audit_.enabled) ++audit_.count.unpoweredCones;
            }
            // Physical fixtures own the sprites masked below. All other
            // verified AGE glow draws need a native shader at night too,
            // including draws issued before the deferred lighting pass.
            if (!writesSurface_ && !signedBlend && !replaced && !fixtureProfile) {
                const bool solar = solarTime_ && lighting_.environment;
                const float power = solar ? solar_.lamps : 1.f;
                const bool billboard = a.pretransformed && !a.strip &&
                    mc3pc::IsStreetBillboard(sh,k,image,prim,count);
                unsigned type=0;
                if (billboard)
                    type = image==mc3pc::street_detail::kHalo ? 3 : 1;
                else if (kind==mc3pc::LightKind::Street)
                    type=5;
                else if (power<.999f) {
                    if (kind==mc3pc::LightKind::Head || kind==mc3pc::LightKind::Rear) type=2;
                    if (image==mc3pc::street_detail::kBroadGlow && a.pretransformed && !a.strip &&
                        mc3pc::IsProjectedGlow(sh,k,prim,count))
                        type=4;
                }
                if (type) {
                    const auto& sprite=mc3pc::lighting::DaylightSprite;
                    auto alt=k;
                    alt.ps=sprite.source;
                    auto* ps=UseNativeProgram(sprite);
                    auto* program=ps ? EnsurePipeline(alt,sh.vs_code,ps) : nullptr;
                    if (program) {
                        auto& params=dayLensBuffer_[type-1];
                        if (!params) {
                            auto block=Upload(256,256);
                            const float values[]{power,float(type),0,0};
                            std::memcpy(block.cpu,values,sizeof(values));
                            params=block.gpu;
                        }
                        cl_->SetGraphicsRootConstantBufferView(0,params);
                        binds_.vsc=params;
                        cl_->SetPipelineState(program);
                        binds_.pso=program;
                        if (audit_.enabled) {
                            if (power<.999f) ++audit_.count.daylightSprites;
                            if (type==1 || type==3 || type==5)
                                ++audit_.count.analyticLampDraws[(type-1)/2];
                        }
                    } else if (audit_.enabled) ++audit_.count.failedMaterials;
                }
            }
            const bool canMask=!signedBlend && count==(a.index_count ? a.index_count : a.draw_count);
            uint64_t projectedCones=0,projectedHalos=0;
            const bool nativeStreet=canMask && lighting_.hasSurface && !lighting_.localDrawn;
            // AGE draws the halo before it supplies the cone. Verified
            // emitters from previous frames already have both pieces.
            if (!lighting_.localDrawn)
                mc3pc::CaptureStreetBillboards(lighting_.lights,lighting_.uniforms.projection,
                                             a,sh,k,c,image,prim,count,
                                             nativeStreet ? &projectedCones : nullptr,
                                             nativeStreet ? &projectedHalos : nullptr);
            if (canMask) {
                skippedSprites=fixtures_.Mask(lighting_.uniforms.projection,a,sh,k,c,image,prim,count,
                                               lighting_.localDrawn,audit_.enabled ? &audit_.count.repeatedLampSprites : nullptr,
                                               audit_.enabled ? &audit_.count.matchedBroadGlows : nullptr,
                                               audit_.enabled ? &audit_.count.cachedLampSprites : nullptr,
                                               lighting_.hasSurface ? &lighting_.lights : nullptr,
                                               audit_.enabled ? &audit_.count.lateOwnedLampSprites : nullptr);
                if (audit_.enabled) {
                    audit_.count.projectedLampCones+=std::popcount(projectedCones & ~skippedSprites);
                    audit_.count.projectedLampHalos+=std::popcount(projectedHalos & ~skippedSprites);
                }
                const uint64_t staticMask=lighting_.hasSurface ? mapLamps_.Mask(
                    lighting_.uniforms.projection,a,sh,k,c,image,prim,count) : 0;
                if (audit_.enabled) audit_.count.mapLampMasks+=std::popcount(staticMask);
                skippedSprites|=projectedCones|projectedHalos|staticMask;
                if (audit_.enabled) audit_.count.replacedSprites+=std::popcount(skippedSprites);
            }
        }
    }
    if constexpr (kPacket<Input>) {
        if (audit_.unresolved && remasterFrame_ && !lighting_.complete && !writesSurface_ &&
            !replaced && k.zen && k.zwrite && (k.wmask & 7) == 7 &&
            lighting_.boundary.Matches(bound_rt_, bound_ds_)) {
            audit_.RecordUnresolved(sh.vh, sh.ph, stages.materialImages[0], stages.materialImages[1],
                                    prim, k.zfunc, k.blend ? k.src : 0, k.blend ? k.dst : 0);
        }
    }
    if (writesSurface_) SetSurfaceBinding(true);
#endif
    if constexpr (kPacket<Input>)
        if (s.comparison) VerifyDraw(s, a, stages, sh, constants, pk, k, c, size, count);
    if (ext_) binds_ = {};

    if constexpr (!kPacket<Input>) if (cap_.file) {
        WriteDrawLine(cap_, s, {prim, count, bound_ds_ ? s.zs.data : 0}, k, c);
        CaptureTextures(s, stages);
        EndDrawLine(cap_, s, a, count, c);
        fprintf(cap_.file, "material %04u vs %016llX ps %016llX vh %016llX ph %016llX"
                           " textures %016llX %016llX %016llX %016llX\n",
                cap_.i - 1, sh.vkey, sh.pkey, sh.vh, sh.ph, stages.materialImages[0],
                stages.materialImages[1], stages.materialImages[2], stages.materialImages[3]);
        CaptureShaders(cap_, s, a, sh, pk);
    }

    // texture views and samplers, viewport and scissor, blend factor and stencil reference
    SetTextureViewsAndSamplers(s, a, stages);
    SetViewportScissor(s, size.w);
    SetBlendFactorStencilRef(s);

    // geometry, counted while the title runs a visibility test
    bool countSamples;
    if constexpr (kPacket<Input>) countSamples = mesh->countSamples;
    else countSamples = mesh ? mesh->countSamples : SimpleState(s, kMCountEnable) != 0;
    uint32_t query = BeginCountedDraw(countSamples);
    // The audited packet remains visible in the stream accounting. Its
    // colour contribution is now projected from the physical headlamp.
#ifdef MC3_NATIVE_SHADERS
    if constexpr (kPacket<Input>) {
        if (audit_.lampTimeline && !remasterFrame_ && !replaced && !skippedSprites) {
            const auto image=stages.materialImages[0];
            if (mc3pc::IsStreetBillboard(sh,k,image,prim,count)) {
                if (image==mc3pc::street_detail::kHalo) audit_.count.originalLampHalos+=count/6;
                else audit_.count.originalLampCones+=count/6;
            } else if (mc3pc::IsFixedStreetCone(sh,k,image,prim,count)) {
                ++audit_.count.originalLampCones;
            }
        }
    }
#endif
    if (!replaced) DrawGeometry(a, sh, k, constants, c, skippedSprites);
    else if (audit_.enabled) ++audit_.count.replacedPasses;
    if (audit_.enabled) {
        ++audit_.count.geometry;
        if constexpr (kPacket<Input>) ++audit_.count.packets;
        ++(mesh ? audit_.count.nativeGeometry : audit_.count.legacyGeometry);
        ++(a.vertices.empty() ? audit_.count.direct : audit_.count.converted);
    }
    EndCountedDraw(query);
#ifdef MC3_NATIVE_SHADERS
    if (writesSurface_) SetSurfaceBinding(false);
#endif
    if (signedBlend) {
        pk.signed_part = 1;
        sh.pkey = PixelHash(pk);
        EnsurePixelShader(pk, sh);
        if (!sh.ps_code) return;
        k.op = eq;
        k.ps = sh.ph;
        if (auto* positive = EnsurePipeline(k, sh.vs_code, sh.ps_code)) {
            cl_->SetPipelineState(positive);
            binds_.pso = positive;
            // Only the PSO changed. Both passes consume the same IA bindings.
            IssueGeometry(a);
            if (audit_.enabled) ++audit_.count.split;
        }
    }
    if constexpr (!kPacket<Input>) {
        if (captureVehicle_ && cap_.file && vehicleDraw_ && vehicleDraw_ <= 96 && sh.prog &&
            prim == 6 && bound_rt_ && bound_ds_ && bound_rt_->gw == 720 && bound_rt_->gh == 480) {
            char name[48];
            std::snprintf(name, sizeof(name), "vehicle-%04u", cap_.i - 1);
            ++vehicleDraw_;
            CapSave(*bound_rt_, name);
        }
    }
}

// rs: the rects buffer, reused across targets
void D3D12Backend::ClearTarget(Target& t, const NativeClearPacket& s, const ClearArgs& c, std::vector<D3D12_RECT>& rs) {
    rs.clear();
    if (c.count && c.rects) {
        for (uint32_t i = 0; i < c.count; i++) {
            int32_t r[4];
            std::memcpy(r, c.rects + size_t(i) * sizeof(r), sizeof(r));
            rs.push_back(ScaledRect(t, r[0], r[1], r[2], r[3]));
        }
    } else {
        const auto& v = s.viewport;
        rs.push_back(ScaledRect(t, int(v.x), int(v.y), int(v.x + v.w), int(v.y + v.h)));
    }
    if (t.depth) {
        Transition(t.res.Get(), t.state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        D3D12_CLEAR_FLAGS cf = D3D12_CLEAR_FLAGS(((c.flags & kClearZ) ? D3D12_CLEAR_FLAG_DEPTH : 0) |
                                                 ((c.flags & kClearStencil) ? D3D12_CLEAR_FLAG_STENCIL : 0));
        float reversed = 1 - std::clamp(c.z, 0.0f, 1.0f);
        cl_->ClearDepthStencilView(Cpu(dsv_heap_.Get(), t.view, dsv_inc_), cf, reversed, UINT8(c.stencil),
                                   UINT(rs.size()), rs.data());
    } else {
        // pixels the CPU wrote before this clear go in first, a later upload would paint over the clear
        if (LatchCpuWrite(t)) UploadTarget(t, s.rt);
        Transition(t.res.Get(), t.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
        float col[4];
        Color(c.color, col);
        for (int i = 0; t.range != 1 && i < 3; i++) col[i] /= t.range;
        // D3DCLEAR_TARGET_R/G/B/A are bits 4 to 7, D3D12's write mask has the same order
        uint8_t mask = uint8_t((c.flags & kClearTarget) >> 4);
        if (mask == D3D12_COLOR_WRITE_ENABLE_ALL) {
            cl_->ClearRenderTargetView(Cpu(rtv_heap_.Get(), t.view, rtv_inc_), col, UINT(rs.size()), rs.data());
        } else {
            ClearChannels(t, col, mask, rs);
        }
    }
    t.drawn = true;
}

// ClearChannels' pipeline for the target format and channel mask, kept in blit_psos_; null when it can't be made
ID3D12PipelineState* D3D12Backend::EnsureClearPipeline(DXGI_FORMAT rtv, uint8_t mask) {
    uint64_t seed = uint64_t(rtv) << 8 | mask;
    auto& pso = blit_psos_[Hash(kClearHlsl, std::strlen(kClearHlsl), seed)];
    if (pso) return pso.Get();
    uint64_t h;
    ID3DBlob* vs = Compile(kClearHlsl, "vs", "vs_5_0", h);
    ID3DBlob* ps = Compile(kClearHlsl, "psmain", "ps_5_0", h);
    if (!vs || !ps) return nullptr;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d = FullScreenPipelineDesc(vs, ps, rtv);
    d.BlendState.RenderTarget[0].RenderTargetWriteMask = mask;
    if (FAILED(dev_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&pso)))) return nullptr;
    return pso.Get();
}

// a clear of some colour channels: drawn over each rect writing only those
void D3D12Backend::ClearChannels(Target& t, const float col[4], uint8_t mask, const std::vector<D3D12_RECT>& rs) {
    ID3D12PipelineState* pso = EnsureClearPipeline(t.fmt, mask);
    if (!pso) {
        LOG_FIRST(4, "d3d12: channel clear pipeline failed, mask %X", mask);
        return;
    }
    SetBlitTarget(Cpu(rtv_heap_.Get(), t.view, rtv_inc_), t.w, t.h);
    Alloc cb = Upload(256, 256);
    std::memcpy(cb.cpu, col, 4 * sizeof(float));
    uint32_t slot = AllocSrvSlots(1);
    for (const D3D12_RECT& r : rs) {
        cl_->RSSetScissorRects(1, &r);
        binds_ = {};
        DrawFullScreen(pso, cb.gpu, slot);
    }
}

void D3D12Backend::Clear(const State& s, uint32_t count, const uint8_t* rects, uint32_t flags, uint32_t color, float z,
                         uint32_t stencil) {
    if (audit_.enabled) ++audit_.count.legacyClears;
    ClearPacket({s.rt, s.zs, s.viewport}, count, rects, flags, color, z, stencil);
}

void D3D12Backend::ClearPacket(const NativeClearPacket& s, uint32_t count, const uint8_t* rects,
                               uint32_t flags, uint32_t color, float z, uint32_t stencil) {
    if (audit_.enabled) ++audit_.count.clears;
    PerfScope perf_clear{g_perf.clear};
    if (cap_.file) {
        CapStep(s.rt);
        fprintf(cap_.file, "%04u clear rt %08X ds %08X flags %X color %08X z %.3f\n", cap_.i++, s.rt.data, s.zs.data,
                flags, color, z);
    }
    Target* rt = (flags & kClearTarget) ? EnsureTarget(s.rt, false) : nullptr;
    Target* ds = (flags & (kClearZ | kClearStencil)) ? EnsureTarget(s.zs, true) : nullptr;
    std::vector<D3D12_RECT> rs;
    ClearArgs c{.count = count, .rects = rects, .flags = flags, .color = color, .z = z, .stencil = stencil};
    for (Target* t : {rt, ds}) {
        if (t) ClearTarget(*t, s, c, rs);
    }
#ifdef MC3_NATIVE_SHADERS
    if (remasterFrame_ && !count) lighting_.boundary.Clear(rt, ds, flags, z);
#endif
}

// one Blit per rect: for formats that differ
void D3D12Backend::CopyByDraw(const Target& src_t, ID3D12Resource* src_res, D3D12_RESOURCE_STATES& src_state,
                              Target& dst_t, const CopyList& l) {
    Transition(src_res, src_state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Transition(dst_t.res.Get(), dst_t.state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rh = Cpu(rtv_heap_.Get(), dst_t.view, rtv_inc_);
    cl_->OMSetRenderTargets(1, &rh, FALSE, nullptr);
    float gw = src_t.gw * l.kx, gh = src_t.gh * l.ky;  // the source in the guest pixels the rects use
    float src_scale = float(src_t.w) / gw;
    float dst_scale = float(dst_t.w) / dst_t.gw;
    bool listed = l.listed;
    uint32_t n = listed ? uint32_t(l.regions.size()) : 1;
    for (uint32_t i = 0; i < n; i++) {
        float whole_w = std::min(gw, float(dst_t.gw));
        float whole_h = std::min(gh, float(dst_t.gh));
        DrawnRect r{.x0 = 0, .y0 = 0, .x1 = whole_w, .y1 = whole_h};
        if (listed) {
            const auto& box = l.regions[i];
            r = {float(box.left), float(box.top), float(box.right), float(box.bottom), float(box.x), float(box.y)};
        }
        if (r.x1 <= r.x0 || r.y1 <= r.y0) continue;
        D3D12_VIEWPORT vp{r.dx * dst_scale, r.dy * dst_scale, (r.x1 - r.x0) * dst_scale, (r.y1 - r.y0) * dst_scale,
                          0, 1};
        LONG right = std::min(LONG(vp.TopLeftX + vp.Width), LONG(dst_t.w));
        LONG bottom = std::min(LONG(vp.TopLeftY + vp.Height), LONG(dst_t.h));
        D3D12_RECT scissor{LONG(vp.TopLeftX), LONG(vp.TopLeftY), right, bottom};
        if (scissor.right <= scissor.left || scissor.bottom <= scissor.top) continue;
        cl_->RSSetViewports(1, &vp);
        cl_->RSSetScissorRects(1, &scissor);
        binds_ = {};
        float uv[4] = {r.x0 / gw, r.y0 / gh, (r.x1 - r.x0) / gw, (r.y1 - r.y0) / gh};
        uint32_t taps = uint32_t(std::ceil(std::max(src_scale / dst_scale, 1.0f) - kTapsSlack));
        float mul = 1 / dst_t.range;
        BlitOptions o{.alpha = true, .taps = taps, .mul = mul, .rtv = dst_t.fmt};
        Blit(src_res, src_t.fmt, uv, o);
    }
    dst_t.drawn = true;
    bound_rt_ = bound_ds_ = nullptr;
}

// one CopyTextureRegion per rect, clamped to both targets
void D3D12Backend::CopyByRegion(const Target& src_t, ID3D12Resource* src_res, D3D12_RESOURCE_STATES& src_state,
                                Target& dst_t, const CopyList& l) {
    Transition(src_res, src_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Transition(dst_t.res.Get(), dst_t.state, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dl{dst_t.res.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION sl{src_res, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    float dst_scale = float(dst_t.w) / dst_t.gw;
    bool listed = l.listed;
    uint32_t n = listed ? uint32_t(l.regions.size()) : 1;
    for (uint32_t i = 0; i < n; i++) {
        D3D12_BOX b{0, 0, 0, std::min(src_t.w, dst_t.w), std::min(src_t.h, dst_t.h), 1};
        uint32_t dx = 0;
        uint32_t dy = 0;
        if (listed) {
            const auto& r = l.regions[i];
            b.left = ScaleUnsigned(r.left, dst_scale);
            b.top = ScaleUnsigned(r.top, dst_scale);
            b.right = std::min(ScaleUnsigned(r.right, dst_scale), src_t.w);
            b.bottom = std::min(ScaleUnsigned(r.bottom, dst_scale), src_t.h);
            dx = ScaleUnsigned(r.x, dst_scale);
            dy = ScaleUnsigned(r.y, dst_scale);
        }
        if (b.right <= b.left || b.bottom <= b.top || dx >= dst_t.w || dy >= dst_t.h) continue;
        b.right = std::min<UINT>(b.right, b.left + dst_t.w - dx);
        b.bottom = std::min<UINT>(b.bottom, b.top + dst_t.h - dy);
        cl_->CopyTextureRegion(&dl, dx, dy, 0, &sl, &b);
    }
    dst_t.drawn = true;
    bound_rt_ = bound_ds_ = nullptr;
}

void D3D12Backend::Copy(const Surface& src, const Surface& dst, uint32_t count, uint32_t src_rects,
                        uint32_t dst_points, float src_kx, float src_ky) {
    NativeCopyPacket request;
    request.source = CaptureNativeSurface(src);
    request.destination = CaptureNativeSurface(dst);
    request.kx = src_kx;
    request.ky = src_ky;
    request.Capture(count, src_rects, dst_points);
    CopyImages(request);
}

void D3D12Backend::CopyPacket(const NativeCopyPacket& copy) {
    if (audit_.enabled) ++audit_.count.packetCopy;
    CopyImages(copy);
}

void D3D12Backend::CopyImages(const NativeCopyPacket& l) {
    const auto& src = l.source;
    const auto& dst = l.destination;
    PerfScope perf_copy{g_perf.copy};
    if (audit_.enabled) ++audit_.count.copies;
    Target* src_t = FindTarget(src, false);
    if (cap_.file) {
        const char* from = "memory";
        if (src_t) from = src_t->drawn ? "target" : "idle target";
        fprintf(cap_.file, "%04u copy %08X %s to %08X\n", cap_.i++, src.data, from, dst.data);
    }
    // pixels the CPU made: the copy happens in memory, textures and targets pick it up from there
    if (!src_t || !src_t->drawn) {
        if (!CopyImageMemory(src.image, dst.image, l.regions)) {
            if (audit_.enabled) ++audit_.count.failedCopy;
            LOG_FIRST(8, "d3d12: CopyRects %08X to %08X skipped", src.data, dst.data);
        } else if (Target* dst_t = FindTarget(dst, false)) {
            UploadTarget(*dst_t, dst);
        }
        return;
    }
    Resolve(*src_t);
    Target* dst_t = EnsureTarget(dst, false);
    if (!dst_t || src_t == dst_t) return;
    if (src_t->fmt != dst_t->fmt || l.kx != 1 || l.ky != 1) {
        // formats or scales differ: drawn across
        CopyByDraw(*src_t, src_t->res.Get(), src_t->state, *dst_t, l);
        return;
    }
    CopyByRegion(*src_t, src_t->res.Get(), src_t->state, *dst_t, l);
    if (cap_.file) {
        char name[32];
        snprintf(name, sizeof(name), "%04u_copy_%08X", cap_.i, dst_t->data);
        CapSave(*dst_t, name);
    }
}

void D3D12Backend::ResizeSwap() {
    HWND hwnd = static_cast<HWND>(app::Window());
    RECT rc;
    GetClientRect(hwnd, &rc);
    uint32_t w = std::max<LONG>(rc.right - rc.left, 1);
    uint32_t h = std::max<LONG>(rc.bottom - rc.top, 1);
    if (w == bb_w_ && h == bb_h_) return;
    Flush();
    for (auto& f : frames_) {
        if (f.fence) WaitFence(f.fence);
    }
    for (auto& b : bb_) b.Reset();
    swap_->ResizeBuffers(kFrames, w, h, DXGI_FORMAT_B8G8R8A8_UNORM, tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0);
    CreateBackBufferViews();
    bb_w_ = w;
    bb_h_ = h;
}

void D3D12Backend::FinishCapture(const Surface& front) {
    CapStep(Surface{});
    if (Target* f = FindTarget(front, false)) CapSave(*f, "final");
    for (auto& t : cap_tex_) {
        char name[32];
        snprintf(name, sizeof(name), "tex_%08X", t.data);
        D3D12_RESOURCE_STATES st = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        CapSave({.res = t.res.Get(), .state = &st, .fmt = t.fmt, .w = t.w, .h = t.h}, name);
    }
    fclose(cap_.file);
    cap_.file = nullptr;
    cap_tex_.clear();
    LOGI("d3d12: frame captured to %s", cap_.dir.string().c_str());
}

void D3D12Backend::UploadGammaRamp() {
    constexpr uint32_t kRampBytes = 256 * 4;  // one BGRA texel per ramp entry
    ramp_dirty_ = false;
    Alloc a = Upload(kRampBytes + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    bool identity = true;
    for (int i = 0; i < 256; i++) {
        uint8_t* p = a.cpu + i * 4;
        p[0] = ramp_[kRampBlue + i];
        p[1] = ramp_[kRampGreen + i];
        p[2] = ramp_[kRampRed + i];
        p[3] = 255;
        identity &= ramp_[kRampRed + i] == i && ramp_[kRampGreen + i] == i && ramp_[kRampBlue + i] == i;
    }
    gamma_ = !identity;
    Transition(lut_.Get(), lut_state_, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dl{lut_.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION sl{a.res, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    sl.PlacedFootprint.Offset = a.off;
    sl.PlacedFootprint.Footprint = {DXGI_FORMAT_B8G8R8A8_UNORM, 256, 1, 1, kRampBytes};
    cl_->CopyTextureRegion(&dl, 0, 0, 0, &sl, nullptr);
}

void D3D12Backend::BlitFrame(Target& t) {
    // 16:9 when the console reports a widescreen display, else 4:3
    bool wide = app::Widescreen();
    float aspect = wide ? 16.0f / 9.0f : 4.0f / 3.0f;
    float w = float(bb_w_);
    float h = float(bb_h_);
    float vw = std::min(w, h * aspect);
    float vh = vw / aspect;
    float uv[4] = {0, 0, 1, 1};
    D3D12_VIEWPORT vp{(w - vw) / 2, (h - vh) / 2, vw, vh, 0, 1};
    D3D12_RECT scissor{0, 0, LONG(bb_w_), LONG(bb_h_)};
    cl_->RSSetViewports(1, &vp);
    cl_->RSSetScissorRects(1, &scissor);
    binds_ = {};
    Transition(t.res.Get(), t.state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    Blit(t.res.Get(), t.fmt, uv, {.gamma = gamma_});
}

void D3D12Backend::RenderUi() {
    std::lock_guard lock(app::UiLock());
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    if (app::kGame.ui) app::kGame.ui(fps_);
    ImGui::Render();
    ID3D12DescriptorHeap* uh[] = {ui_heap_.Get()};
    cl_->SetDescriptorHeaps(1, uh);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), cl_.Get());
}

void D3D12Backend::DrawFrame(Target* t, uint32_t bi) {
    D3D12_RESOURCE_STATES bs = D3D12_RESOURCE_STATE_PRESENT;
    Transition(bb_[bi].Get(), bs, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE rh = Cpu(rtv_heap_.Get(), kRtvCount + bi, rtv_inc_);
    float black[4] = {0, 0, 0, 1};
    cl_->ClearRenderTargetView(rh, black, 0, nullptr);
    cl_->OMSetRenderTargets(1, &rh, FALSE, nullptr);
    bound_rt_ = bound_ds_ = nullptr;
    if (t) BlitFrame(*t);
    RenderUi();
    Transition(bb_[bi].Get(), bs, D3D12_RESOURCE_STATE_PRESENT);
}

void D3D12Backend::ReleaseOldTextures() {
    constexpr uint64_t kSweepEvery = 60;    // presents between sweeps
    constexpr size_t kTexturesKept = 2048;  // no sweep below this many
    constexpr uint64_t kIdleFrames = 600;
    // textures unused for ten seconds go, levels stream theirs in and out
    if (presents_ % kSweepEvery != 0 || textures_.size() <= kTexturesKept) return;
    for (auto it = textures_.begin(); it != textures_.end();) {
        if (it->second.frame + kIdleFrames < presents_) {
            CurrentFrame().garbage.push_back(it->second.res);
            it = textures_.erase(it);
        } else {
            ++it;
        }
    }
}

void D3D12Backend::ResetFrame() {
    Frame& f = CurrentFrame();
    if (f.fence && fence_->GetCompletedValue() < f.fence) {
        auto perf_wait = PerfClock::now();
        WaitFence(f.fence);
        g_perf.wait += PerfMs(perf_wait);
    }
    f.alloc->Reset();
    f.garbage.clear();
    f.used = 0;
    f.srv = 0;
    cl_->Reset(f.alloc.Get(), nullptr);
    Begin();
}

void D3D12Backend::CountFps() {
    fps_n_++;
    auto now = std::chrono::steady_clock::now();
    double el = std::chrono::duration<double>(now - fps_t_).count();
    if (el >= 0.5) {
        fps_ = fps_n_ / el;
        fps_n_ = 0;
        fps_t_ = now;
    }
}

#include "mc3_present.inl"
void D3D12Backend::Present(const Surface& front) {
    PresentSurface(CaptureNativeSurface(front));
}

void D3D12Backend::PresentPacket(const NativeSurfaceView& front) {
    if (audit_.enabled) ++audit_.count.packetPresent;
    PresentSurface(front);
}

void D3D12Backend::PresentSurface(const NativeSurfaceView& front) {
    PerfScope perf_present{g_perf.present};
    const bool snapshot = audit_.screen && g_capture.exchange(false);
    if (cap_.file) {
        FinishCapture(front);
    } else if (presents_ == 2000 && std::getenv("MC3_CAPTURE")) {
        g_capture.store(true);
    } else if (!packetFrame_ && !audit_.screen && g_capture.exchange(false) && CaptureOn()) {
        StartCapture(cap_);
        captureVehicle_ = audit_.vehicle;
        vehicleDraw_ = 0;
    }
    ResizeSwap();
    Target* t = EnsureTarget(front, false);
    if (t && LatchCpuWrite(*t)) UploadTarget(*t, front);
    if (t) Resolve(*t);
    if (ramp_dirty_) UploadGammaRamp();
    Transition(lut_.Get(), lut_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    uint32_t bi = swap_->GetCurrentBackBufferIndex();
    if (!t || !PostProcess(*t)) DrawFrame(t, bi);
    if (snapshot) {
        auto state = D3D12_RESOURCE_STATE_PRESENT;
        Transition(bb_[bi].Get(), state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        std::vector<uint8_t> pixels;
        if (ReadBack(bb_[bi].Get(), bb_w_, bb_h_, pixels)) {
            CaptureLog shot{};
            shot.dir = audit_.dir;
            const auto name = "frame-" + std::to_string(presents_);
            WriteBmp(shot, name.c_str(), pixels, bb_w_, bb_h_);
#ifdef MC3_NATIVE_SHADERS
            if (remasterFrame_) CaptureLightMaps(presents_);
#endif
        }
        Transition(bb_[bi].Get(), state, D3D12_RESOURCE_STATE_PRESENT);
    }
    audit_.Present();
    Submit(false);
    present_fence_[presents_ % (kFrames + 1)].store(fence_value_);
    DeliverReports();
    bool vsync = app::Get().vsync;
    auto perf_swap = PerfClock::now();
    swap_->Present(vsync ? 1 : 0, !vsync && tearing_ ? DXGI_PRESENT_ALLOW_TEARING : 0);
    g_perf.swap += PerfMs(perf_swap);

    presents_++;
    presents_seen_.store(presents_);
    frame_++;
    ReleaseOldTextures();
    ResetFrame();
    CountFps();
    if (diag::Perf()) {
        LogPerf();
        if (presents_ % 600 == 0) LOGI("perf: reused geometry upload bytes %llu", static_cast<unsigned long long>(reusedGeometryBytes_));
    }
    ApplySettings();
}

// the slot is not reused before the caller's wait: the title runs at most one present ahead
void D3D12Backend::WaitGpuFrame(uint64_t n) {
    uint64_t fence = present_fence_[n % (kFrames + 1)].load();
    if (fence > fence_->GetCompletedValue()) fence_->SetEventOnCompletion(fence, nullptr);
}

void D3D12Backend::ApplySettings() {
    if (texturedumper::Update()) ReleasePackTextures();
    float want = app::RenderScale(guest_h_);
    bool remake = ext_ && ext_->Settings();
    const auto detail=mc3::reflectionLevel.load(std::memory_order_relaxed);
    if(reflection_!=detail){
        reflection_=detail;
        for(auto it=targets_.begin();it!=targets_.end();){
            auto current=it++;
            if(current->second.environment) ReleaseTarget(current);
        }
    }
    if (std::fabs(want - scale_) > 1e-4f || remake) {
        Flush();
        for (auto& [key, tg] : targets_) (tg.depth ? free_dsv_ : free_rtv_).push_back(tg.view);
        targets_.clear();

        scale_ = want;
        if (ext_) ext_->Reset(*this);
        bound_rt_ = bound_ds_ = nullptr;
    }
}

// the target resolved, then shrunk with o when it is not guest sized BGRA; res null on failure
D3D12Backend::CopySource D3D12Backend::PrepareCopySource(Target& t, const ShrinkOptions& o) {
    Resolve(t);
    CopySource out{t.res.Get(), nullptr};
    if (t.w != t.gw || t.h != t.gh || t.fmt != kBgra) {
        out.down = Shrink(t.res.Get(), t.state, t.fmt, t.gw, t.gh, o);
        out.res = out.down.Get();
    } else {
        Transition(t.res.Get(), t.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    }
    return out;
}

// long unused: the title freed it and other data is at this address now
bool D3D12Backend::TargetStale(uint32_t data) const {
    auto it = target_used_.find(data);
    uint64_t used = it == target_used_.end() ? 0 : it->second;
    return frame_ - used > kStaleFrames;
}

// the CPU reads a surface the GPU drew: bring the pixels back
void D3D12Backend::Sync(uint32_t data, uint32_t) {
    auto it = targets_.find(TargetMapKey(data, false));
    if (it == targets_.end() || !it->second.drawn || TargetStale(data)) return;
    PerfScope perf_sync{g_perf.sync};
    g_perf.syncs++;
    if (diag::Perf()) {
        LOG_FIRST(16, "perf: read-back of %08X (%ux%u guest, %ux%u host)", data, it->second.gw, it->second.gh,
                  it->second.w, it->second.h);
    }
    Target& t = it->second;
    // src.down, when there is one, stays alive until ReadBack is done
    CopySource src = PrepareCopySource(t, {});
    if (!src.res) return;
    std::vector<uint8_t> px;
    if (!ReadBack(src.res, t.gw, t.gh, px)) return;
    // color targets are 32 bit linear in guest memory, the pitch rounds to 64 bytes
    uint32_t pitch = GuestPitch(t.gw);
    uint8_t* guest = static_cast<uint8_t*>(kernel::HostPtr(data));
    for (uint32_t y = 0; y < t.gh; y++) std::memcpy(guest + size_t(y) * pitch, &px[size_t(y) * t.gw * 4], t.gw * 4);
    t.read = std::move(px);
    t.drawn = false;
    t.sig = MemSig(t.data, t.bytes);
}

// A NOOVERWRITE lock: the console reads whatever the GPU has finished, so a surface locked every frame gets the newest
// finished copy (a frame or two old) and the CPU never waits on the GPU; one locked now and then still waits in Sync
void D3D12Backend::SyncLate(uint32_t data) {
    if (!DeliverLate(data)) Sync(data, 0);
    RecordLate(data);
}

bool D3D12Backend::DeliverLate(uint32_t data) {
    std::lock_guard lock(late_lock_);
    auto it = late_.find(data);
    if (it == late_.end()) return false;
    Late& l = it->second;
    uint64_t done = fence_->GetCompletedValue();
    uint64_t now = presents_seen_.load();
    int best = -1;
    for (int i = 0; i < kFrames; i++) {
        bool finished = l.fence[i] && l.fence[i] <= done;
        bool recent = now - l.frame[i] <= uint64_t(kFrames) + 1;
        bool newest = best < 0 || l.fence[i] > l.fence[best];
        if (finished && recent && newest) best = i;
    }
    if (best < 0) {
        if (diag::Perf()) {
            LOG_FIRST(16, "perf: late %08X nothing finished: done %llu now %llu, slots %llu/%llu %llu/%llu %llu/%llu",
                      data, (unsigned long long)done, (unsigned long long)now, (unsigned long long)l.fence[0],
                      (unsigned long long)l.frame[0], (unsigned long long)l.fence[1], (unsigned long long)l.frame[1],
                      (unsigned long long)l.fence[2], (unsigned long long)l.frame[2]);
        }
        return false;
    }
    if (l.fence[best] > l.delivered) {
        uint8_t* p = nullptr;
        // the last row is not padded to the pitch: a range to the end of the pitch fails to map
        D3D12_RANGE rr{0, size_t(l.row_pitch) * (l.gh - 1) + l.gw * 4};
        if (FAILED(l.rb[best]->Map(0, &rr, reinterpret_cast<void**>(&p)))) return false;
        uint32_t pitch = GuestPitch(l.gw);
        uint8_t* dst = static_cast<uint8_t*>(kernel::HostPtr(data));
        for (uint32_t y = 0; y < l.gh; y++) std::memcpy(dst + size_t(y) * pitch, p + size_t(y) * l.row_pitch, l.gw * 4);
        D3D12_RANGE none{0, 0};
        l.rb[best]->Unmap(0, &none);
        l.delivered = l.fence[best];
    }
    return true;
}

// a slot set for another size: its buffers go with the frame
void D3D12Backend::ResetLate(Late& l, const Target& t) {
    auto& garbage = CurrentFrame().garbage;
    for (auto& r : l.rb) {
        if (r) garbage.push_back(r);
    }
    if (l.down) garbage.push_back(l.down);
    l = Late{};
    l.gw = t.gw;
    l.gh = t.gh;
}

// the target as a guest sized BGRA copy source, shrunk into l.down when it is not one already
ID3D12Resource* D3D12Backend::PrepareLateSource(Target& t, Late& l) {
    ShrinkOptions reuse{.into = l.down.Get(), .into_state = l.down_state};
    CopySource src = PrepareCopySource(t, reuse);
    if (src.down) {
        l.down = src.down;
        l.down_state = D3D12_RESOURCE_STATE_COPY_SOURCE;
    }
    return src.res;
}

// src into the readback buffer of the slot, made on first use
void D3D12Backend::RecordLateCopy(Late& l, uint32_t slot, ID3D12Resource* src) {
    D3D12_RESOURCE_DESC rd = src->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
    UINT rows;
    UINT64 row_size;
    UINT64 bytes;
    dev_->GetCopyableFootprints(&rd, 0, 1, 0, &fp, &rows, &row_size, &bytes);
    if (!l.rb[slot]) {
        D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC bd = BufferDesc(bytes);
        if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST,
                                                 nullptr, IID_PPV_ARGS(&l.rb[slot])))) {
            return;
        }
    }
    D3D12_TEXTURE_COPY_LOCATION dl{l.rb[slot].Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dl.PlacedFootprint = fp;
    D3D12_TEXTURE_COPY_LOCATION sl{src, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    cl_->CopyTextureRegion(&dl, 0, 0, 0, &sl, nullptr);
    l.row_pitch = fp.Footprint.RowPitch;
    l.fence[slot] = fence_value_ + 1;  // the next Submit carries it
    l.frame[slot] = presents_;
    l.next = (slot + 1) % kFrames;
}

void D3D12Backend::RecordLate(uint32_t data) {
    auto it = targets_.find(TargetMapKey(data, false));
    if (it == targets_.end() || TargetStale(data)) return;
    Target& t = it->second;
    PerfScope perf_sync{g_perf.sync};
    g_perf.lates++;
    // what DeliverLate or Sync left in guest memory is no CPU write to upload back
    t.sig = MemSig(t.data, t.bytes);
    t.read.clear();
    std::lock_guard lock(late_lock_);
    Late& l = late_[data];
    if (l.gw != t.gw || l.gh != t.gh) {
        if (diag::Perf()) LOG_FIRST(16, "perf: late %08X ring reset, %ux%u -> %ux%u", data, l.gw, l.gh, t.gw, t.gh);
        ResetLate(l, t);
    }
    // a copy for a later lock, unless the GPU is a whole ring behind
    uint32_t slot = l.next;
    if (l.fence[slot] > fence_->GetCompletedValue()) return;
    ID3D12Resource* src = PrepareLateSource(t, l);
    if (!src) return;
    RecordLateCopy(l, slot, src);
}

// filters src into a new w x h target, left as a copy source
ComPtr<ID3D12Resource> D3D12Backend::Shrink(ID3D12Resource* src, D3D12_RESOURCE_STATES& st, DXGI_FORMAT fmt,
                                            uint32_t w, uint32_t h, const ShrinkOptions& o) {
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC td = Texture2DDesc(DXGI_FORMAT_B8G8R8A8_UNORM, w, h);
    td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE cv{};
    cv.Format = td.Format;
    ComPtr<ID3D12Resource> down = o.into;
    D3D12_RESOURCE_STATES down_state = o.into ? o.into_state : D3D12_RESOURCE_STATE_RENDER_TARGET;
    g_perf.shrinks++;
    if (free_rtv_.empty()) return nullptr;
    if (down) {
        Transition(down.Get(), down_state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    } else if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &td,
                                                    D3D12_RESOURCE_STATE_RENDER_TARGET, &cv, IID_PPV_ARGS(&down)))) {
        return nullptr;
    }
    // borrows the next free view without taking it, only for this recording
    D3D12_CPU_DESCRIPTOR_HANDLE rh = Cpu(rtv_heap_.Get(), free_rtv_.back(), rtv_inc_);
    dev_->CreateRenderTargetView(down.Get(), nullptr, rh);
    Transition(src, st, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    SetBlitTarget(rh, w, h);
    float uv[4] = {0, 0, 1, 1};
    Blit(src, fmt, uv, {.alpha = true, .taps = o.taps, .mul = o.mul});
    Transition(down.Get(), down_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    return down;
}

// Copy a single-plane diagnostic image to the CPU with tightly packed rows.
bool D3D12Backend::ReadBack(ID3D12Resource* res, uint32_t w, uint32_t h, std::vector<uint8_t>& out, uint32_t texelBytes) {
    if (audit_.enabled) ++audit_.count.readbacks;
    D3D12_RESOURCE_DESC rd = res->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
    UINT rows;
    UINT64 row_size;
    UINT64 bytes;
    dev_->GetCopyableFootprints(&rd, 0, 1, 0, &fp, &rows, &row_size, &bytes);
    const size_t stride = size_t(w) * texelBytes;
    if (row_size < stride || h > rows) return false;
    ComPtr<ID3D12Resource> rb;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC bd = BufferDesc(bytes);
    if (FAILED(dev_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                             IID_PPV_ARGS(&rb)))) {
        return false;
    }
    D3D12_TEXTURE_COPY_LOCATION dl{rb.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dl.PlacedFootprint = fp;
    D3D12_TEXTURE_COPY_LOCATION sl{res, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    cl_->CopyTextureRegion(&dl, 0, 0, 0, &sl, nullptr);
    Flush();
    uint8_t* p = nullptr;
    rb->Map(0, nullptr, reinterpret_cast<void**>(&p));
    out.resize(stride * h);
    for (uint32_t y = 0; y < h; y++) std::memcpy(&out[size_t(y) * stride], p + size_t(y) * fp.Footprint.RowPitch, stride);
    rb->Unmap(0, nullptr);
    return true;
}

void D3D12Backend::CapSave(const CapImage& img, const char* name) {
    ComPtr<ID3D12Resource> down = Shrink(img.res, *img.state, img.fmt, img.w, img.h, {.mul = img.mul});
    std::vector<uint8_t> px;
    if (down && ReadBack(down.Get(), img.w, img.h, px)) WriteBmp(cap_, name, px, img.w, img.h);
}

void D3D12Backend::CapSave(Target& t, const char* name) {
    DXGI_FORMAT fmt = t.depth ? kDepthRead : t.fmt;
    float mul = t.depth ? 1 : t.range;
    CapSave({.res = t.res.Get(), .state = &t.state, .fmt = fmt, .w = t.gw, .h = t.gh, .mul = mul}, name);
}

// the frame moves to another target: save the one it leaves
void D3D12Backend::CapStep(const Surface& rt) {
    uint32_t d = rt.header ? mem::VirtualFromPhysical(rt.data) : 0;
    if (d == cap_.rt) return;
    auto it = targets_.find(TargetMapKey(cap_.rt, false));
    if (cap_.rt && it != targets_.end()) {
        char name[32];
        snprintf(name, sizeof(name), "%04u_%08X", cap_.i, cap_.rt);
        CapSave(it->second, name);
    }
    auto z = targets_.find(TargetMapKey(cap_.rt, true));
    if (cap_.rt && z != targets_.end()) {
        char name[32];
        snprintf(name, sizeof(name), "%04u_%08X_z", cap_.i, cap_.rt);
        CapSave(z->second, name);
    }
    cap_.rt = d;
}

void D3D12Backend::Capture(Target& t, const char* tag, float mul) {
    if (!cap_.file) return;
    char name[32];
    snprintf(name, sizeof(name), "%04u_%s_%08X", cap_.i, tag, t.data);
    CapSave({.res = t.res.Get(), .state = &t.state, .fmt = t.fmt, .w = t.gw, .h = t.gh, .mul = mul}, name);
}

void D3D12Backend::SetGamma(const uint8_t* ramp) {
    std::memcpy(ramp_, ramp, sizeof(ramp_));
    ramp_dirty_ = true;
}

}  // namespace

std::unique_ptr<Backend> CreateBackend() { return std::make_unique<D3D12Backend>(); }

}  // namespace gpu









