// Bake on a cache miss. The source was uploaded by BindTexture and is
// already in shader-resource state on this command list. Drawing into our
// own target preserves the guest memory and the Original style's SRV.
void D3D12Backend::PrepareHud(const NativeDrawPacket& packet, const DrawShaders& sh,
                             DrawTextures& stages) {
    if (!stages.res[0] || stages.rt[0] || !packet.images[0] || stages.hudOverride ||
        stages.sv[0].ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D) return;
    const auto& d = packet.images[0].desc;
    if (d.width != d.height || (d.width != 128 && d.width != 256)) return;
    const uint64_t image = stages.materialImages[0];
    const unsigned kind = mc3pc::HudKind(image,stages.hudIndices,d.width,d.format,sh.vh,sh.ph);
    if (!kind) return;

    // Output textures are small and immutable. Include the palette to keep
    // animated map colours separate. Limit the cache for modded palettes.
    const uint64_t key = Hash(&kind,sizeof(kind),image);
    auto found = hudLibrary_.find(key);
    if (found == hudLibrary_.end()) {
        auto& program = kind == 50 ? mc3pc::lighting::BakeLettering :
                        kind < 20 ? mc3pc::lighting::BakeType :
                        kind < 40 ? mc3pc::lighting::BakeDials : mc3pc::lighting::BakeMap;
        auto* pipeline = LightingPipeline(program, kBgra);
        if (!pipeline || hudLibrary_.size() >= 208) {
            if (audit_.enabled) ++audit_.count.hudFailures;
            return;
        }
        // Keep the 152 less common layouts at 512x512. The 8x
        // analytic clocks, dials and maps use the extra precision.
        const unsigned scale = kind == 50 || pavingSize_ < 4096 ? 4u : 8u;
        const uint32_t size = d.width * scale;
        auto desc = Texture2DDesc(kBgra, size, size);
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        auto state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        ComPtr<ID3D12Resource> target;
        if (FAILED(dev_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,
                                                 IID_PPV_ARGS(&target)))) {
            if (audit_.enabled) ++audit_.count.hudFailures;
            return;
        }
        struct Params {
            uint32_t kind, scale;
            float width, height;
        } params{kind, scale, float(d.width), float(d.height)};
        static_assert(sizeof(params)==16);
        Alloc cb = Upload(256,256);
        std::memcpy(cb.cpu, &params, sizeof(params));

        // OMSetRenderTargets copies the descriptor. This scratch RTV is also
        // used by the road library, never concurrently on this command list.
        auto dest = Cpu(rtv_heap_.Get(), kLightBase+LightMapCount, rtv_inc_);
        dev_->CreateRenderTargetView(target.Get(), nullptr, dest);
        RunLightPass(pipeline, dest, size, size, cb.gpu, {stages.res[0],stages.sv[0].Format}, {}, {}, {});
        Transition(target.Get(), state, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        found = hudLibrary_.emplace(key, std::move(target)).first;
        if (audit_.enabled) {
            ++audit_.count.hudBuilds;
            audit_.count.hudKinds |= uint64_t(1) << kind;
            LOG_FIRST(192, "mc3: HUD %u, %ux%u, source %016llx, layout %016llx",
                      kind, size, size, image, stages.hudIndices);
        }
    }
    // Keep the original coordinate range, sampler (including WRAP for
    // the radar's circular mask), scissor, colour, blend and depth tests.
    stages.res[0] = found->second.Get();
    stages.sv[0].Format = kBgra;
    stages.sv[0].Texture2D.MipLevels = 1;
    if (audit_.enabled) {
        if (kind == 50) ++audit_.count.hudLetters;
        else if (kind < 20) ++audit_.count.hudType;
        else if (kind < 40) ++audit_.count.hudDials;
        else ++audit_.count.hudMap;
    }
}
