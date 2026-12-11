void VulkanBackend::DropEffect() {
    auto& e=effect_;
    for(auto& v:e.views) {
        for(auto x:v.reads) if(x)vkDestroyImageView(device_,x,nullptr);
        for(auto x:v.writes) if(x)vkDestroyImageView(device_,x,nullptr);
    }
    for(auto& t:e.textures)DestroyImage(t);
    for(auto x:e.pipelines)if(x)vkDestroyPipeline(device_,x,nullptr);
    for(auto x:e.modules)if(x)vkDestroyShaderModule(device_,x,nullptr);
    for(auto x:e.samplers)if(x)vkDestroySampler(device_,x,nullptr);
    if(e.layout)vkDestroyPipelineLayout(device_,e.layout,nullptr);
    if(e.set)vkDestroyDescriptorSetLayout(device_,e.set,nullptr);
    e={};
}
bool VulkanBackend::ExecuteEffect(const ComputeEffect& plan,const gpu::Target& depth,const gpu::Target& color) {
    HitchScope trace(g_hitch.ao);
    auto find=[&](const gpu::Target& t)->Target* {
        const auto& s=t.surface;
        auto i=targets_.find(TargetMapKey(s.base,s.format,s.samples,t.depth,t.width,t.key));
        return i==targets_.end()?nullptr:&i->second;
    };
    auto* source=find(depth);auto* destination=find(color);
    if(!source || !destination || !source->read_view || !destination->img.attach || !storage_formats_)return false;
    auto& e=effect_;
    if(e.id!=plan.id || e.w!=depth.w || e.h!=depth.h) {
        // Changed render scale/device: finish old uses before replacing resources.
        if(e.set || !e.textures.empty()) { Submit(true);Begin();DropEffect(); }
        e.textures.resize(plan.textures.size());e.views.resize(plan.dispatches.size());
        for(size_t i=0;i<plan.textures.size();++i) {
            const auto& t=plan.textures[i];ImageDesc d{Vk(t.format),t.width,t.height,VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT};
            d.levels=t.mips;d.layers=t.layers;
            VkFormatProperties props{};vkGetPhysicalDeviceFormatProperties(physical_,d.format,&props);
            if(!(props.optimalTilingFeatures&VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) || !CreateImage(d,e.textures[i]))return false;
        }
        std::vector<VkDescriptorSetLayoutBinding> bindings;
        bindings.push_back({0,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
        for(uint32_t i=0;i<2;++i)bindings.push_back({kSpirvPassTexture+i,VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
        for(uint32_t i=0;i<4;++i)bindings.push_back({kSpirvPassStorage+i,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr});
        for(uint32_t i=0;i<5;++i) {
            VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            s.magFilter=s.minFilter=i==2?VK_FILTER_LINEAR:VK_FILTER_NEAREST;
            s.mipmapMode=i==2?VK_SAMPLER_MIPMAP_MODE_LINEAR:VK_SAMPLER_MIPMAP_MODE_NEAREST;
            s.addressModeU=s.addressModeV=s.addressModeW=i==1?VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT:
                i==4?VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER:VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            s.maxLod=VK_LOD_CLAMP_NONE;s.borderColor=VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
            if(vkCreateSampler(device_,&s,nullptr,&e.samplers[i])!=VK_SUCCESS)return false;
            bindings.push_back({kSpirvPassSampler+i,VK_DESCRIPTOR_TYPE_SAMPLER,1,VK_SHADER_STAGE_COMPUTE_BIT,&e.samplers[i]});
        }
        VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        si.flags=VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;si.bindingCount=uint32_t(bindings.size());si.pBindings=bindings.data();
        if(vkCreateDescriptorSetLayout(device_,&si,nullptr,&e.set)!=VK_SUCCESS)return false;
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};li.setLayoutCount=1;li.pSetLayouts=&e.set;
        if(vkCreatePipelineLayout(device_,&li,nullptr,&e.layout)!=VK_SUCCESS)return false;
        e.pipelines.resize(plan.shader_count);e.modules.resize(plan.shader_count);
        for(uint32_t i=0;i<plan.shader_count;++i) {
            std::vector<uint8_t> code;
            if(!CompileHlsl(plan.shader(i,ShaderTarget::Spirv),L"cs_6_0",code,ShaderTarget::Spirv))return false;
            e.modules[i]=Module(code);if(!e.modules[i])return false;
            VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};pi.layout=e.layout;
            pi.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,e.modules[i],"main"};
            if(vkCreateComputePipelines(device_,cache_,1,&pi,nullptr,&e.pipelines[i])!=VK_SUCCESS)return false;
        }
        auto view=[&](EffectView v,bool write,VkImageView& out) {
            const auto& t=plan.textures[v.texture];VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image=e.textures[v.texture].image;vi.format=Vk(t.format);
            vi.viewType=t.layers>1?VK_IMAGE_VIEW_TYPE_2D_ARRAY:VK_IMAGE_VIEW_TYPE_2D;
            vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,v.mip,write?1:t.mips-v.mip,v.first,v.layers};
            return vkCreateImageView(device_,&vi,nullptr,&out)==VK_SUCCESS;
        };
        for(size_t i=0;i<plan.dispatches.size();++i) {
            const auto& d=plan.dispatches[i];auto& v=e.views[i];
            for(size_t j=0;j<2;++j)if(d.reads[j].texture>=0 && !view(d.reads[j],false,v.reads[j]))return false;
            for(size_t j=0;j<4;++j)if(d.writes[j].texture>=0 && !view(d.writes[j],true,v.writes[j]))return false;
        }
        if(!EnsurePass(Pass::Ao,destination->fmt,destination->samples))return false;
        e.id=plan.id;e.w=depth.w;e.h=depth.h;
    }
    if(cap_) CapSave(*destination,"ao_before");
    std::vector<Alloc> constants;
    for(const auto& data:plan.constants) {
        auto a=Take(CurrentFrame().consts,data.size(),ubo_align_);if(!a.cpu)return false;
        std::memcpy(a.cpu,data.data(),data.size());constants.push_back(a);
    }
    EndRendering();Transition(source->img,kReadOnly);
    for(auto& t:e.textures)Transition(t,VK_IMAGE_LAYOUT_GENERAL);
    auto barrier=[&] {
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        b.srcStageMask=b.dstStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        b.srcAccessMask=VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT;
        b.dstAccessMask=VK_ACCESS_2_SHADER_READ_BIT|VK_ACCESS_2_SHADER_WRITE_BIT;
        VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};d.memoryBarrierCount=1;d.pMemoryBarriers=&b;vkCmdPipelineBarrier2(Cmd(),&d);
    };
    for(size_t i=0;i<plan.dispatches.size();++i) {
        barrier();const auto& d=plan.dispatches[i];const auto& v=e.views[i];
        const auto& a=constants[d.constants];VkDescriptorBufferInfo cb{a.buffer,a.offset,plan.constants[d.constants].size()};
        VkDescriptorImageInfo images[6]{};VkWriteDescriptorSet writes[7]{};uint32_t n=0;
        auto& c=writes[n++];c.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;c.dstBinding=0;c.descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        c.descriptorCount=1;c.pBufferInfo=&cb;
        for(uint32_t j=0;j<6;++j) {
            const bool read=j<2;const auto ref=read?d.reads[j]:d.writes[j-2];if(ref.texture==-2)continue;
            images[j]={VK_NULL_HANDLE,ref.texture==-1?source->read_view:read?v.reads[j]:v.writes[j-2],
                ref.texture==-1?kReadOnly:VK_IMAGE_LAYOUT_GENERAL};
            auto& w=writes[n++];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.descriptorCount=1;
            w.dstBinding=read?kSpirvPassTexture+j:kSpirvPassStorage+j-2;
            w.descriptorType=read?VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE:VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;w.pImageInfo=&images[j];
        }
        vkCmdBindPipeline(Cmd(),VK_PIPELINE_BIND_POINT_COMPUTE,e.pipelines[d.shader]);
        vkCmdPushDescriptorSetKHR(Cmd(),VK_PIPELINE_BIND_POINT_COMPUTE,e.layout,0,n,writes);
        vkCmdDispatch(Cmd(),d.x,d.y,d.z);
    }
    auto& output=e.textures[plan.output];Transition(output,kReadOnly);
    PassConstants c;VkViewport vp{0,0,float(color.w),float(color.h),0,1};RECT sc{0,0,LONG(color.w),LONG(color.h)};
    RunPass(Pass::Ao,destination->img,destination->img.attach,destination->fmt,output.view,c,vp,sc,destination->samples);
    EndRendering();Unbind();
    if(cap_) CapSave(*destination,"ao_after");
    Unbind();return true;
}
