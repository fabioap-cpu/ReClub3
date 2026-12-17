static constexpr char mcFx[] = R"fx(

Texture2D newer:register(t1);

SamplerState linearClamp:register(s0);
cbuffer Params:register(b0){float2 pixel; float unused; float aa; float4 reserved;}
struct Coord{float4 pos:SV_POSITION;float2 uv:TEXCOORD0;};
Coord vs(uint id:SV_VertexID){
    Coord o; o.uv=float2((id<<1)&2,id&2); o.pos=float4(o.uv*float2(2,-2)+float2(-1,1),0,1); return o;
}
float luma(float3 c){return dot(c,float3(.299,.587,.114));}
float3 now(float2 p){return newer.SampleLevel(linearClamp,p,0).rgb;}
float4 compose(Coord i):SV_TARGET {
    float2 p=i.uv;
    float3 c=now(p);
    if(aa>0){
        float3 a=now(p-float2(pixel.x,0)),b=now(p+float2(pixel.x,0));
        float3 d=now(p-float2(0,pixel.y)),e=now(p+float2(0,pixel.y));
        float dx=abs(luma(a-b)),dy=abs(luma(d-e));
        float3 edge=dx>dy?a+b:d+e;
        c=lerp(c,edge*.5,aa*smoothstep(.045,.22,dx+dy)*.55);
    }
    return float4(saturate(c),1);
}
)fx";
bool D3D12Backend::PostProcess(Target& t) {
    if(!mc3::active || mc3::paused || mc3::rate!=30 || !mc3::aa)return false;
    if(!EnsurePassPipeline(mcFx,"compose",kBgra,-1))return false;
    auto target=Cpu(rtv_heap_.Get(),kRtvCount+kFrames,rtv_inc_);
    if(!post_ || post_->GetDesc().Width!=bb_w_ || post_->GetDesc().Height!=bb_h_){
        if(post_)Release(std::move(post_));
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        auto desc=Texture2DDesc(kBgra,bb_w_,bb_h_);
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        postState_=D3D12_RESOURCE_STATE_RENDER_TARGET;
        if(FAILED(dev_->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,postState_,nullptr,IID_PPV_ARGS(&post_))))return false;
        dev_->CreateRenderTargetView(post_.Get(),nullptr,target);
    }
    Transition(post_.Get(),postState_,D3D12_RESOURCE_STATE_RENDER_TARGET);
    float black[4]={};
    cl_->ClearRenderTargetView(target,black,0,nullptr);
    SetBlitTarget(target,bb_w_,bb_h_);
    BlitFrame(t);
    Transition(post_.Get(),postState_,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ID3D12Resource* src[]={nullptr,post_.Get(),nullptr};
    DXGI_FORMAT fmt[]={kBgra,kBgra,kBgra};
    float p[8]={1.f/bb_w_,1.f/bb_h_,1,mc3::aa*.5f,0,0};
    uint32_t bi=swap_->GetCurrentBackBufferIndex();
    auto bs=D3D12_RESOURCE_STATE_PRESENT;
    Transition(bb_[bi].Get(),bs,D3D12_RESOURCE_STATE_RENDER_TARGET);
    auto rh=Cpu(rtv_heap_.Get(),kRtvCount+bi,rtv_inc_);
    Pass(mcFx,"compose",kBgra,rh,bb_w_,bb_h_,src,fmt,p,-1);
    RenderUi();
    Transition(bb_[bi].Get(),bs,D3D12_RESOURCE_STATE_PRESENT);
    return true;
}
