// Shared CACAO dispatch description for the native APIs. Same scene boundary,
// constants, quality levels and texture layout as the DX12 path above.
void AmbientOcclusion::ResetScene() {
    impl_->last_scene=impl_->armed_scene=0; impl_->failed=impl_->reported=false;
    impl_->quality=impl_->quality_reader ? std::clamp(impl_->quality_reader(),0,3) : 0;
}
void AmbientOcclusion::ResolveScene(gpu::SceneContext& context,const gpu::State& state,
    gpu::Target& depth,gpu::Target* color,const gpu::ResolveArgs& args) {
    const int quality=impl_->quality_reader ? std::clamp(impl_->quality_reader(),0,3) : 0;
    if(quality!=impl_->quality) { impl_->failed=impl_->reported=false; impl_->quality=quality; }
    const auto& scene=state.scene_projection;
    if(!quality || impl_->failed || !scene.valid || !scene.opaque_pass || !scene.id || impl_->last_scene==scene.id ||
       !depth.depth || args.source!=4 || args.dst_format!=22 || depth.w<32 || depth.h<32 || !color ||
       color->w!=depth.w || color->h!=depth.h || color->samples!=depth.samples ||
       scene.viewport.x1 || scene.viewport.y1 || scene.viewport.x2!=int(depth.width) || scene.viewport.y2!=int(depth.height) ||
       args.rect.x1 || args.rect.y1 || args.rect.x2!=int(depth.width) || args.rect.y2!=int(depth.height)) return;
    if(!scene.lighting_complete) { impl_->armed_scene=scene.id; return; }
    if(impl_->armed_scene!=scene.id) return;
    gpu::ComputeEffect plan; plan.id=0x4332434143414Full;
    const uint32_t w=depth.w,h=depth.h,hw=(w+1)/2,hh=(h+1)/2;
    plan.textures={{DXGI_FORMAT_R32_FLOAT,w,h,1,1},{DXGI_FORMAT_R32_FLOAT,hw,hh,4,4},
        {DXGI_FORMAT_R8_UNORM,w,h,1,1},{DXGI_FORMAT_R8G8_UNORM,hw,hh,1,4},
        {DXGI_FORMAT_R16G16B16A16_FLOAT,hw,hh,1,4},{DXGI_FORMAT_R8G8_UNORM,hw,hh,1,4}};
    plan.shader_count=10; plan.output=2;
    plan.shader=[](uint32_t i,gpu::ShaderTarget target){return AmbientOcclusionShader(kEntries[i],2,target);};
    const auto settings=ContactSettings(quality);
    FFX_CACAO_BufferSizeInfo sizes{}; FFX_CACAO_UpdateBufferSizeInfo(w,h,FFX_CACAO_FALSE,&sizes);
    const FFX_CACAO_Matrix4x4 projection{{{1.f/scene.tan_x,0,0,0},{0,1.f/scene.tan_y,0,0},
        {0,0,0,1},{0,0,scene.near_z,0}}};
    FFX_CACAO_Constants constants{};
    FFX_CACAO_UpdateConstants(&constants,&settings,&sizes,&projection,nullptr);
    constants.NDCToViewAdd[0]+=scene.offset_x; constants.NDCToViewAdd[1]+=scene.offset_y;
    constants.DepthBufferUVToViewAdd[0]+=scene.offset_x; constants.DepthBufferUVToViewAdd[1]+=scene.offset_y;
    auto save=[&]{const auto* data=reinterpret_cast<const uint8_t*>(&constants); plan.constants.emplace_back(data,data+sizeof(constants));};
    save();
    for(int i=0;i<4;++i) { FFX_CACAO_UpdatePerPassConstants(&constants,&settings,&sizes,i); save(); }
    auto pass=[&](uint32_t shader,uint32_t cb,uint32_t x,uint32_t y,uint32_t z=1)->gpu::EffectDispatch& {
        plan.dispatches.emplace_back(); auto& d=plan.dispatches.back();
        d.shader=shader; d.constants=cb; d.x=x;d.y=y;d.z=z; return d;
    };
    auto& resolve=pass(depth.samples>1?1:0,0,(w+7)/8,(h+7)/8);
    resolve.reads[0]={-1}; resolve.writes[0]={0};
    auto& pyramid=pass(2,0,(hw+7)/8,(hh+7)/8); pyramid.reads[0]={0};
    for(uint32_t i=0;i<4;++i) pyramid.writes[i]={1,i,0,4};
    auto& normals=pass(3,0,(hw+7)/8,(hh+7)/8); normals.reads[0]={0}; normals.writes[0]={4,0,0,4};
    for(uint32_t i=0;i<4;++i) {
        auto& d=pass(quality+3,i+1,quality==3?(hw+7)/8:((hw+3)/4+4)/5,quality==3?(hh+7)/8:(hh+15)/16,quality==3?1:5);
        d.reads[0]={1,0,i,1};d.reads[1]={4,0,0,4};d.writes[0]={3,0,i,1};
    }
    for(uint32_t i=0;i<4;++i) {
        auto& d=pass(7,i+1,(hw+59)/60,(hh+43)/44); d.reads[0]={3,0,i,1};d.writes[0]={5,0,i,1};
    }
    auto& apply=pass(quality==1?9:8,0,(w+7)/8,(h+7)/8);apply.reads[0]={5,0,0,4};apply.writes[0]={2};
    if(!context.ExecuteEffect(plan,depth,*color)) {
        impl_->failed=true; LOGR("AO: native CACAO failed; native lighting preserved");
    } else if(!impl_->reported) {
        impl_->reported=true; LOGR("AO: native FidelityFX CACAO active, quality=%d %ux%u samples=%u",quality,w,h,depth.samples);
    }
    impl_->last_scene=scene.id;
}
bool AmbientOcclusion::BoundScene(gpu::SceneContext& context,const gpu::State& state,gpu::Target* color,gpu::Target* depth) {
    const auto& scene=state.scene_projection;
    if(!color || !depth || !scene.lighting_complete || impl_->armed_scene!=scene.id || impl_->last_scene==scene.id) return false;
    auto tagged=state; tagged.scene_projection.opaque_pass=true;
    gpu::ResolveArgs args{}; args.source=4; args.dst_format=22; args.rect=scene.viewport;
    const auto before=impl_->last_scene;
    ResolveScene(context,tagged,*depth,color,args);
    return impl_->last_scene!=before;
}
