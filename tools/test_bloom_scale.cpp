// Private fixture: execute the title's blur on a sub-texel highlight at higher render scales.
#define main HdrPipelineMain
#define C2_RASTER_HEIGHT 256
#include "test_hdr_pipeline.cpp"
#undef main

int main() {
  for(bool vertical:{false,true}) {
    auto code=Microcode(vertical?0x19798:0x1541C); gpu::ShaderInfo info;
    gpu::g_shader_hooks=nullptr;
    Raster native(gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info));
    Afterimage hooks(nullptr); gpu::g_shader_hooks=&hooks;
    Raster patched(gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info));
    std::string invalid="float4 ft = t0.Sample(s0, uv);";
    Check(!hooks.TransformPixelSource(code.data(),code.size(),invalid),"changed blur layout is refused");
    for(float scale:{1.f,1.25f,2.f,3.f,4.f}) {
        auto c=Constants(vertical?921:918); c[219]={W/scale,H/scale,0,0};
        auto data=Inputs();
        const float center=std::floor(W/(2*scale))+.5f;
        for(unsigned y=0;y<H;++y) for(unsigned x=0;x<W;++x) {
            float distance=(((vertical?y:x)+.5f)/scale-center)/.3f;
            float v=std::exp(-.5f*distance*distance);
            data[0][y*W+x]={v,v,v,0};
        }
        auto before=native.Draw(data,c),after=patched.Draw(data,c);
        auto reversals=[&](const auto& pixels) {
            float total=0;
            for(unsigned x=unsigned(center*scale)+2;x+1<W && x<(center+6)*scale;++x)
                total+=std::max(0.f,pixels[vertical?(x+1)*W:x+1][0]-pixels[vertical?x*W:x][0]);
            return total;
        };
        printf("%s scale %.2f outward brightness reversals: native %.8f patched %.8f\n",vertical?"vertical":"horizontal",scale,reversals(before),reversals(after));
        if(scale==1) Check(before==after,"native resolution remains bit-identical");
        Check(reversals(after)<.000001f,"scaled bloom has no outward brightness stripes");
        for(bool hdr:{false,true}) {
            data=Inputs({.8f,.4f,.2f,.37f});
            auto uniform=patched.Draw(data,c,hdr);
            if(!hdr) {
                auto reference=native.Draw(data,c);
                for(unsigned channel=0;channel<4;++channel)
                    Near(uniform[W*(H/2)+W/2][channel],reference[W*(H/2)+W/2][channel],.000001f,"SDR uniform brightness and alpha unchanged");
            }
            for(const auto& pixel:uniform) for(unsigned channel=0;channel<4;++channel)
                Near(pixel[channel],uniform[W*(H/2)+W/2][channel],.000001f,"uniform light remains uniform including edges");
        }
    }
  }
}
