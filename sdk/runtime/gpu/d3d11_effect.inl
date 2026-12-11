bool D3D11Backend::ExecuteEffect(const ComputeEffect& plan,const gpu::Target& depth,const gpu::Target& color) {
    auto find=[&](const gpu::Target& t)->Target* {
        const auto& s=t.surface;
        auto i=targets_.find(TargetMapKey(s.base,s.format,s.samples,t.depth,t.width,t.key));
        return i==targets_.end()?nullptr:&i->second;
    };
    auto* source=find(depth); auto* destination=find(color);
    if(!source || !destination || !source->srv || !destination->rtv) return false;
    auto& e=effect_;
    if(e.id!=plan.id || e.w!=depth.w || e.h!=depth.h) {
        e={};
        e.textures.resize(plan.textures.size());e.shaders.resize(plan.shader_count);e.views.resize(plan.dispatches.size());
        for(size_t i=0;i<plan.textures.size();++i) {
            const auto& t=plan.textures[i];
            D3D11_TEXTURE2D_DESC d{};d.Width=t.width;d.Height=t.height;d.MipLevels=t.mips;d.ArraySize=t.layers;
            d.Format=t.format;d.SampleDesc.Count=1;d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
            if(FAILED(dev_->CreateTexture2D(&d,nullptr,&e.textures[i]))) return false;
        }
        for(uint32_t i=0;i<plan.shader_count;++i) {
            std::vector<uint8_t> code;
            if(!CompileHlsl(plan.shader(i,ShaderTarget::Dxbc),L"cs_5_0",code,ShaderTarget::Dxbc) ||
               FAILED(dev_->CreateComputeShader(code.data(),code.size(),nullptr,&e.shaders[i]))) return false;
        }
        auto srv=[&](EffectView v,ComPtr<ID3D11ShaderResourceView>& out) {
            const auto& t=plan.textures[v.texture]; D3D11_SHADER_RESOURCE_VIEW_DESC d{};d.Format=t.format;
            if(t.layers>1) { d.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
                d.Texture2DArray={v.mip,t.mips-v.mip,v.first,v.layers}; }
            else { d.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;d.Texture2D={v.mip,t.mips-v.mip}; }
            return SUCCEEDED(dev_->CreateShaderResourceView(e.textures[v.texture].Get(),&d,&out));
        };
        for(size_t i=0;i<plan.dispatches.size();++i) {
            const auto& d=plan.dispatches[i];auto& views=e.views[i];
            for(size_t j=0;j<d.reads.size();++j) if(d.reads[j].texture>=0 && !srv(d.reads[j],views.reads[j])) return false;
            for(size_t j=0;j<d.writes.size();++j) {
                const auto v=d.writes[j];if(v.texture<0)continue;
                const auto& t=plan.textures[v.texture];D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};desc.Format=t.format;
                if(t.layers>1) { desc.ViewDimension=D3D11_UAV_DIMENSION_TEXTURE2DARRAY;desc.Texture2DArray={v.mip,v.first,v.layers}; }
                else {desc.ViewDimension=D3D11_UAV_DIMENSION_TEXTURE2D;desc.Texture2D.MipSlice=v.mip;}
                if(FAILED(dev_->CreateUnorderedAccessView(e.textures[v.texture].Get(),&desc,&views.writes[j])))return false;
            }
        }
        if(!srv({int(plan.output)},e.output))return false;
        for(uint32_t i=0;i<5;++i) {
            D3D11_SAMPLER_DESC s{};s.Filter=i==2?D3D11_FILTER_MIN_MAG_MIP_LINEAR:D3D11_FILTER_MIN_MAG_MIP_POINT;
            s.AddressU=s.AddressV=s.AddressW=i==1?D3D11_TEXTURE_ADDRESS_MIRROR:i==4?D3D11_TEXTURE_ADDRESS_BORDER:D3D11_TEXTURE_ADDRESS_CLAMP;
            s.ComparisonFunc=D3D11_COMPARISON_ALWAYS;s.MaxLOD=D3D11_FLOAT32_MAX;
            if(FAILED(dev_->CreateSamplerState(&s,&e.samplers[i])))return false;
        }
        D3D11_BLEND_DESC b{};auto& rt=b.RenderTarget[0];rt.BlendEnable=TRUE;
        rt.SrcBlend=D3D11_BLEND_DEST_COLOR;rt.DestBlend=D3D11_BLEND_ZERO;rt.BlendOp=D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha=D3D11_BLEND_ZERO;rt.DestBlendAlpha=D3D11_BLEND_ONE;rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask=D3D11_COLOR_WRITE_ENABLE_RED|D3D11_COLOR_WRITE_ENABLE_GREEN|D3D11_COLOR_WRITE_ENABLE_BLUE;
        if(FAILED(dev_->CreateBlendState(&b,&e.blend)) || !EnsurePass(Pass::Ao))return false;
        e.id=plan.id;e.w=depth.w;e.h=depth.h;
    }
    // Allocate every constant before touching the game surface. The compute passes
    // only write their own scratch images until the final, validated composite.
    if(cap_) CapSave(*destination,"ao_before");
    std::vector<Alloc> constants;
    Reserve(consts_,kDrawConsts);
    for(const auto& data:plan.constants) {
        auto a=Upload(consts_,uint32_t(data.size()),kCbAlign);if(!a.cpu)return false;
        std::memcpy(a.cpu,data.data(),data.size());constants.push_back(a);
    }
    Unmap();
    ctx_->OMSetRenderTargets(0,nullptr,nullptr);
    ID3D11ShaderResourceView* empty_reads[2]{};ID3D11UnorderedAccessView* empty_writes[4]{};
    ID3D11SamplerState* samplers[5]{};for(size_t i=0;i<5;++i)samplers[i]=e.samplers[i].Get();
    ctx_->CSSetSamplers(0,5,samplers);
    for(size_t i=0;i<plan.dispatches.size();++i) {
        const auto& d=plan.dispatches[i];const auto& views=e.views[i];
        ID3D11ShaderResourceView* reads[2]{};ID3D11UnorderedAccessView* writes[4]{};
        for(size_t j=0;j<2;++j)reads[j]=d.reads[j].texture==-1?source->srv.Get():views.reads[j].Get();
        for(size_t j=0;j<4;++j)writes[j]=views.writes[j].Get();
        const UINT offset=constants[d.constants].offset/16;
        const UINT count=UINT((plan.constants[d.constants].size()+kCbAlign-1)/kCbAlign*kCbAlign/16);
        ctx_->CSSetConstantBuffers1(0,1,consts_.buffer.GetAddressOf(),&offset,&count);
        ctx_->CSSetShader(e.shaders[d.shader].Get(),nullptr,0);
        ctx_->CSSetShaderResources(0,2,reads);ctx_->CSSetUnorderedAccessViews(0,4,writes,nullptr);
        ctx_->Dispatch(d.x,d.y,d.z);
        ctx_->CSSetShaderResources(0,2,empty_reads);ctx_->CSSetUnorderedAccessViews(0,4,empty_writes,nullptr);
    }
    ctx_->CSSetShader(nullptr,nullptr,0);
    PassConstants c;D3D11_VIEWPORT vp{0,0,float(color.w),float(color.h),0,1};RECT sc{0,0,LONG(color.w),LONG(color.h)};
    RunPass(Pass::Ao,destination->rtv.Get(),e.output.Get(),c,vp,sc);
    Unbind();
    if(cap_) CapSave(*destination,"ao_after");
    Unbind();return true;
}
