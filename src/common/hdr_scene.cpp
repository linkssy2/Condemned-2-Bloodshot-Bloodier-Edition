#include "hdr_scene.h"
#include "gpu/hdr_output.h"
#include "core/log.h"
#include <algorithm>
#include <cstring>

namespace condemned2 {
HdrProgram IdentifyHdrProgram(const uint32_t* code,size_t count) {
    if(!code || (count!=33 && count!=225 && count!=129 && count!=72 && count!=147))return HdrProgram::Other;
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<count;++i)for(int s=24;s>=0;s-=8)hash=(hash^uint8_t(code[i]>>s))*1099511628211ull;
    // Exact own-TU programs; no native shader bytes are shipped.
    if(count==33 && hash==0xF1197A347666E41Dull)return HdrProgram::Downsample;
    if(count==225 && hash==0x85F28A36B7489EE2ull)return HdrProgram::Blur;
    if(count==129 && hash==0x2BCC6CDFB767FF26ull)return HdrProgram::BlurSecond;
    if(count==72 && hash==0xB10E6B085E71A7EDull)return HdrProgram::Exposure;
    if(count==147 && hash==0xCB243749E566353Bull)return HdrProgram::Film;
    return HdrProgram::Other;
}
std::string HdrPixelOutput(const uint32_t* code,size_t count) {
    const std::string alpha=R"(
    // The title's alpha is bloom metadata, not linear radiance.
    if (g_ext.z == 1.0) oC[0].a = round(saturate(oC[0].a)*255.0)/255.0;
)";
    const auto program=IdentifyHdrProgram(code,count);
    if(program==HdrProgram::Exposure)return R"(
    if (g_ext.z == 1.0) {
        // r0 retains native pre-exposure H. Rebuild only its >1 screen-blend extension.
        float3 C = t1.Sample(s1, i.v[3].xy).rgb;
        float3 Bq = t2.Sample(s2, i.v[0].xy).rgb;
        float3 Bs = t3.Sample(s3, i.v[1].xy).rgb;
        float3 Bt = t0.Sample(s0, i.v[2].xy).rgb;
        float3 A = max(c[200].x*C + c[200].y*Bq + c[200].z*Bs, 0.0);
        float3 B = max(c[200].w*(Bq+Bs+Bt), 0.0);
        float3 H = 1.0-(1.0-saturate(A))*(1.0-saturate(B))+max(A-1.0,0.0)+max(B-1.0,0.0);
        float exposure = max(c[202].z, 0.0);
        float atWhite = c[202].y*(1.0-exp(-exposure));
        float slope = c[202].y*exposure*exp(-exposure);
        float3 extended = lerp(H, atWhite + slope*(H-1.0), c[202].x);
        oC[0].rgb = float3(H.x > 1.0 ? max(extended.x, 0.0) : oC[0].r,
                          H.y > 1.0 ? max(extended.y, 0.0) : oC[0].g,
                          H.z > 1.0 ? max(extended.z, 0.0) : oC[0].b);
    }
)"+alpha;
    if(program==HdrProgram::Film)return R"(
    if (g_ext.z == 1.0) {
        // Restore brightness with one gain: per-channel gains recolor graded fire/highlights.
        float3 source = max(t0.Sample(s0, i.v[0].xy).rgb, 0.0);
        float3 luma = float3(0.2126, 0.7152, 0.0722);
        float gain = max(dot(source, luma) / max(dot(saturate(source), luma), 0.00001), 1.0);
        oC[0].rgb *= gain;
    }
)"+alpha;
    return alpha;
}
bool TransformHdrPixelSource(const uint32_t* code,size_t count,std::string& source) {
    const auto program=IdentifyHdrProgram(code,count);
    if(program==HdrProgram::Blur || program==HdrProgram::BlurSecond) {
        const std::string from="float4 ft = t0.Sample(s0, uv);";
        size_t matches=0,at=0;
        while((at=source.find(from,at))!=std::string::npos){++matches;at+=from.size();}
        if(matches!=15){LOGR("bloom: refused changed native blur layout (%zu samples)",matches);return false;}
        const std::string axis=program==HdrProgram::Blur?"x":"y";
        // Reconstruct the native bilinear footprint along this blur's axis.
        // Host-sized taps otherwise leave gaps between the authored one-texel offsets.
        const std::string to=from+"\n            if (size."+axis+" > c[219]."+axis+" && c[219]."+axis+" > 0.0) {\n"
            "                float nativePixel = uv."+axis+" * c[219]."+axis+" - 0.5;\n"
            "                float2 lower = uv, upper = uv;\n"
            "                lower."+axis+" = (floor(nativePixel) + 0.5) / c[219]."+axis+";\n"
            "                upper."+axis+" = lower."+axis+" + 1.0 / c[219]."+axis+";\n"
            "                ft = lerp(t0.Sample(s0, lower), t0.Sample(s0, upper), frac(nativePixel));\n"
            "            }";
        at=0;while((at=source.find(from,at))!=std::string::npos){source.replace(at,from.size(),to);at+=to.size();}
        return true;
    }
    if(program!=HdrProgram::Film)return true;
    const std::string from="float4 ft = t0.Sample(s0, uv);";
    const std::string to=from+"\n            if (g_ext.z == 1.0) ft.rgb = C2HdrSampleSdr(t0, s0, uv, size).rgb;";
    size_t found=0,at=0;
    while((at=source.find(from,at))!=std::string::npos){++found;at+=from.size();}
    if(found!=5){LOGR("HDR: refused changed native film shader layout (%zu samples)",found);return false;}
    at=0;while((at=source.find(from,at))!=std::string::npos){source.replace(at,from.size(),to);at+=to.size();}
    source.insert(0,gpu::kHdrPresentationHlsl);
    return true;
}
bool HdrScene::Same(const gpu::Surface&a,const gpu::Surface&b) const {
    return a.base==b.base && a.format==b.format && a.samples==b.samples && a.pitch==b.pitch;
}
HdrScene::SurfaceState* HdrScene::Find(const gpu::Surface& sf) {
    for(size_t i=0;i<count_;++i)if(Same(sf,surfaces_[i].surface))return &surfaces_[i];return nullptr;
}
void HdrScene::Reset(gpu::SceneContext& context) {
    enabled_=context.HdrEnabled();failed_=frame_=false;count_=captures_=width_=height_=0;program_=HdrProgram::Other;
}
void HdrScene::Present(gpu::SceneContext& context) {
    enabled_=context.HdrEnabled();frame_=false;count_=captures_=0;program_=HdrProgram::Other;
}
void HdrScene::Begin(const gpu::State&s,const uint32_t* code,size_t count,const gpu::ShaderInfo* info) {
    if(!enabled_ || failed_ || !info || info->exports!=1 || info->writes_depth)return;
    const uint32_t ci=s.Reg(gpu::kRbColorInfo),si=s.Reg(gpu::kRbSurfaceInfo);
    gpu::Surface sf{ci&0xFFF,(ci>>16)&15,1u<<std::min((si>>16)&3,2u),si&0x3FFF};
    if(sf.format!=0)return;
    const auto&p=s.scene_projection;
    const uint32_t w=std::max(sf.pitch,s.tiled_width);
    // The main camera first renders a valid quarter-size velocity view. Only
    // the separately tagged world opaque pass identifies the actual color scene.
    const bool scene=p.valid && p.opaque_pass && p.id && p.viewport.x1==0 && p.viewport.y1==0 && p.viewport.x2==int(w) && p.viewport.y2>=32;
    if(scene && !frame_){frame_=true;width_=w;height_=uint32_t(p.viewport.y2);surfaces_[0]={sf,false,true};count_=1;}
    if(!frame_)return;
    const auto program=IdentifyHdrProgram(code,count);
    if(program!=HdrProgram::Other)program_=program;
    if(program!=HdrProgram::Other && !Find(sf)) {
        if(count_==surfaces_.size()){failed_=true;return;}
        surfaces_[count_++]={sf,false};
    }
}
bool HdrScene::Selected(const gpu::Surface& sf,bool depth) const {
    if(depth || !Active())return false;
    for(size_t i=0;i<count_;++i)if(Same(sf,surfaces_[i].surface))return true;
    return false;
}
bool HdrScene::Bound(gpu::SceneContext& context,gpu::Target* target) {
    if(failed_){context.SetFrameHdr(false);return false;}
    if(!Active() || !target || target->key!=kTarget)return false;
    auto* s=Find(target->surface);if(!s)return false;
    context.SetFrameHdr(true);
    if(s->seeded)return false;
    if(s->preserve && !context.SeedTarget(*target,0)){failed_=true;context.SetFrameHdr(false);LOGR("HDR: scene preservation failed; native SDR frame fallback");return true;}
    s->seeded=true;return true;
}
bool HdrScene::Failed(uint64_t key) {
    if(key!=kTarget)return false;failed_=true;LOGR("HDR: scene target unavailable; native SDR frame fallback");return true;
}
void HdrScene::Resolve(const gpu::Target& source,const gpu::ResolveArgs& args,uint64_t& key,DXGI_FORMAT& format) {
    if(!Active() || source.depth || (source.key!=kTarget && source.key!=0x4332414654455249ull) ||
       args.source!=0 || args.dst_faces!=1 || args.dst_format!=6 || args.exp_bias!=0)return;
    key=0;format=DXGI_FORMAT_R16G16B16A16_FLOAT;
}
void HdrScene::Capture(gpu::SceneContext& context,gpu::Target& source,const gpu::ResolveArgs& args) {
    if(!Active() || source.depth || args.source!=0)return;
    unsigned bit=0;const char* name=nullptr;
    if(program_==HdrProgram::Exposure){bit=2;name="hdr_exposure";}
    else if(program_==HdrProgram::Film){bit=4;name="hdr_film";}
    else if(!(captures_&1) && source.width==width_ && source.height==height_){bit=1;name="hdr_scene";}
    if(bit && !(captures_&bit)){captures_|=bit;context.Capture(source,name,1);}
}
}
