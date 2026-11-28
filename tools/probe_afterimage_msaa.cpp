// Actual GPU seed/copy-back shader test; no production sources modified.
#define main fp32_recurrence_probe_unused_main
#include "probe_afterimage_precision.cpp"
#undef main
#include "gpu/resolve_shader.h"

namespace {
struct Bridge : Raster {
    ComPtr<ID3D12DescriptorHeap> destinations;
    Bridge():Raster("float4 main():SV_Target{return 0;}") {
        D3D12_DESCRIPTOR_HEAP_DESC d{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,4,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        HR(dev->CreateDescriptorHeap(&d,IID_PPV_ARGS(&destinations)),"bridge RTV heap");
        d={D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,9,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        HR(dev->CreateDescriptorHeap(&d,IID_PPV_ARGS(&views)),"bridge SRV heap");
    }
    D3D12_CPU_DESCRIPTOR_HANDLE Rtv(unsigned index){auto h=destinations->GetCPUDescriptorHandleForHeapStart();h.ptr+=index*dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);return h;}
    D3D12_CPU_DESCRIPTOR_HANDLE Srv(unsigned index){auto h=views->GetCPUDescriptorHandleForHeapStart();h.ptr+=index*dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);return h;}
    D3D12_GPU_DESCRIPTOR_HANDLE GpuSrv(unsigned index){auto h=views->GetGPUDescriptorHandleForHeapStart();h.ptr+=index*dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);return h;}
    ComPtr<ID3D12Resource> Texture(unsigned width,DXGI_FORMAT fmt,unsigned samples,unsigned rtv,unsigned srv){
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=width;d.Height=H;d.DepthOrArraySize=d.MipLevels=1;d.Format=fmt;d.SampleDesc.Count=samples;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};ComPtr<ID3D12Resource> result;
        HR(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&result)),"bridge texture");
        dev->CreateRenderTargetView(result.Get(),nullptr,Rtv(rtv));
        if(srv<9){D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Format=fmt;v.ViewDimension=samples>1?D3D12_SRV_DIMENSION_TEXTURE2DMS:D3D12_SRV_DIMENSION_TEXTURE2D;v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;if(samples==1)v.Texture2D.MipLevels=1;dev->CreateShaderResourceView(result.Get(),&v,Srv(srv));}
        return result;
    }
    ComPtr<ID3D12PipelineState> Pipeline(const std::string& source,const char* pixel,DXGI_FORMAT format,unsigned target_samples){
        auto vs=Compile("#define vs main\n"+source,L"vs_6_0");
        auto ps=Compile(std::string("#define ")+pixel+" main\n"+source,L"ps_6_0");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};d.pRootSignature=root.Get();d.VS={vs->GetBufferPointer(),vs->GetBufferSize()};d.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        d.BlendState.RenderTarget[0].RenderTargetWriteMask=15;d.SampleMask=UINT_MAX;d.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;d.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;d.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;d.NumRenderTargets=1;d.RTVFormats[0]=format;
        d.SampleDesc.Count=target_samples; // Exact new destination-count policy.
        ComPtr<ID3D12PipelineState> p;HR(dev->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&p)),"bridge pipeline with destination sample count");return p;
    }
    void DrawStage(ID3D12PipelineState* p,unsigned target,unsigned source,unsigned width){
        list->SetPipelineState(p);list->SetGraphicsRootDescriptorTable(1,GpuSrv(source));
        auto rt=Rtv(target);list->OMSetRenderTargets(1,&rt,false,nullptr);
        D3D12_VIEWPORT vp{0,0,float(width),float(H),0,1};D3D12_RECT sc{0,0,LONG(width),LONG(H)};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);list->DrawInstanced(4,1,0,0);
    }
    std::pair<ComPtr<ID3D12Resource>,D3D12_PLACED_SUBRESOURCE_FOOTPRINT> Readback(ID3D12Resource* src){
        auto desc=src->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 size=0;dev->GetCopyableFootprints(&desc,0,1,0,&fp,nullptr,nullptr,&size);
        auto result=Buffer(size,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
        Barrier(src,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION from{src,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}};
        D3D12_TEXTURE_COPY_LOCATION to{result.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};to.PlacedFootprint=fp;list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        Barrier(src,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);return {result,fp};
    }
    void Run(unsigned samples){
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS quality{DXGI_FORMAT_R8G8B8A8_UNORM,samples,D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE,0};
        HR(dev->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS,&quality,sizeof(quality)),"query actual MSAA support");Check(quality.NumQualityLevels>0,"required MSAA count supported");
        auto input=Texture(W,DXGI_FORMAT_R8G8B8A8_UNORM,samples,0,0);
        auto seed=Texture(W,DXGI_FORMAT_R32G32B32A32_FLOAT,1,1,3);
        auto back=Texture(W,DXGI_FORMAT_R8G8B8A8_UNORM,samples,2,6);
        auto inspection=Texture(W*samples,DXGI_FORMAT_R32G32B32A32_FLOAT,1,3,99);
        const std::string single=std::string("#define DISPLAY_GAMMA 0\n#define FILTER 0\n#define MS 0\n")+gpu::kResolveHlsl;
        const std::string multi=std::string("#define DISPLAY_GAMMA 0\n#define FILTER 0\n#define MS 1\n")+gpu::kResolveHlsl;
        const std::string fill=single+R"(
float4 sample_fill(O i,uint sample:SV_SampleIndex):SV_Target {
    uint x=uint(i.p.x),y=uint(i.p.y);
    return float4((x+37*sample)&255,(y*17+71*sample)&255,(x&1)?8:0,(x*3+13*sample)&255)/255.0;
})";
        const std::string inspect=multi+R"(
float4 sample_check(O i):SV_Target {
    uint width,height,samples;img.GetDimensions(width,height,samples);
    uint x=uint(i.p.x);return img.Load(int2(x%width,uint(i.p.y)),x/width);
})";
        auto pfill=Pipeline(fill,"sample_fill",DXGI_FORMAT_R8G8B8A8_UNORM,samples);
        auto pseed=Pipeline(multi,"ps",DXGI_FORMAT_R32G32B32A32_FLOAT,1);
        auto pback=Pipeline(single,"ps",DXGI_FORMAT_R8G8B8A8_UNORM,samples);
        auto pcheck=Pipeline(inspect,"sample_check",DXGI_FORMAT_R32G32B32A32_FLOAT,1);
        HR(allocator->Reset(),"bridge allocator reset");HR(list->Reset(allocator.Get(),nullptr),"bridge list reset");
        float constants[8]={0,0,float(W),float(H),float(samples),0,0,1};void* mapped;D3D12_RANGE none{0,0};
        HR(cb->Map(0,&none,&mapped),"bridge constants map");std::memcpy(mapped,constants,sizeof(constants));cb->Unmap(0,nullptr);
        ID3D12DescriptorHeap* heaps[]={views.Get()};list->SetDescriptorHeaps(1,heaps);list->SetGraphicsRootSignature(root.Get());list->SetGraphicsRootConstantBufferView(0,cb->GetGPUVirtualAddress());list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        DrawStage(pfill.Get(),0,0,W);Barrier(input.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        DrawStage(pseed.Get(),1,0,W);auto seed_read=Readback(seed.Get());
        DrawStage(pback.Get(),2,3,W);Barrier(back.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        DrawStage(pcheck.Get(),3,6,W*samples);auto sample_read=Readback(inspection.Get());
        HR(list->Close(),"bridge close");ID3D12CommandList* commands[]={list.Get()};queue->ExecuteCommandLists(1,commands);HR(queue->Signal(fence.Get(),++sequence),"bridge signal");HR(fence->SetEventOnCompletion(sequence,event),"bridge fence event");Check(WaitForSingleObject(event,10000)==WAIT_OBJECT_0,"bridge GPU completed");
        void *a,*b;HR(seed_read.first->Map(0,nullptr,&a),"seed read");HR(sample_read.first->Map(0,nullptr,&b),"copy-back sample read");
        double max_seed_error=0,max_back_error=0;
        for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x)for(unsigned channel=0;channel<4;++channel){
            double expected=0;for(unsigned sample=0;sample<samples;++sample){unsigned codes[]={((x+37*sample)&255),((y*17+71*sample)&255),((x&1)?8u:0u),((x*3+13*sample)&255)};expected+=codes[channel]/255.;}expected/=samples;
            float actual=reinterpret_cast<float*>(static_cast<unsigned char*>(a)+y*seed_read.second.Footprint.RowPitch)[x*4+channel];
            max_seed_error=std::max(max_seed_error,std::abs(actual-expected)*255);Check(std::abs(actual-expected)*255<.0001,"MSAA seed averages actual distinct samples into FP32");
            float first=0;
            for(unsigned sample=0;sample<samples;++sample){float v=reinterpret_cast<float*>(static_cast<unsigned char*>(b)+y*sample_read.second.Footprint.RowPitch)[(sample*W+x)*4+channel];if(!sample)first=v;else Check(v==first,"FP32 copy-back writes every destination MSAA sample identically");
                max_back_error=std::max(max_back_error,std::abs(double(v)-actual)*255);Check(std::abs(v-actual)*255<=.5001,"copy-back UNORM conversion within half byte");}
        }
        seed_read.first->Unmap(0,&none);sample_read.first->Unmap(0,&none);
        std::printf("MSAA%u UNORM->FP32single->UNORM%u allsamples: seedMaxErrorBytes=%.9g copyBackMaxErrorBytes=%.9g\n",samples,samples,max_seed_error,max_back_error);
    }
};
}
int main(){Bridge bridge;bridge.Run(2);bridge.Run(8);std::printf("PASS %u physical MSAA seed/copy-back checks\n",checks);}
