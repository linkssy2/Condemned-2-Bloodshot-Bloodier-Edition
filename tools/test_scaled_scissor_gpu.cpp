#define main HdrPipelineMain
#define C2_RASTER_HEIGHT 768
#include "test_hdr_pipeline.cpp"
#undef main
int main(){
    Raster raster("float4 main():SV_Target{return 1.0;}");
    auto data=Inputs();std::array<Pixel,256> c{};
    for(const auto [split,scale]:{std::pair{352,1200.f/720},std::pair{112,1.f},std::pair{112,1.25f},std::pair{112,1.5f},std::pair{112,1.875f}}){
        D3D12_VIEWPORT vp{0,0,float(W),split*scale,0,1};
        D3D12_RECT old{0,0,LONG(W),LONG(split*scale)};
        const auto bounds=gpu::ScaledPixelRect({0,0,int(W),split},scale);
        D3D12_RECT fixed{0,0,LONG(W),bounds.y2};
        auto before=raster.Draw(data,c,false,&vp,&old);
        vp.Height=float(bounds.y2);
        auto after=raster.Draw(data,c,false,&vp,&fixed);
        unsigned missing=0;
        for(unsigned y=0;y<H;++y){
            const float expected=y+.5f<split*scale?1.f:0.f;
            Near(after[y*W][0],expected,0,"fractional viewport and scissor agree at each pixel centre");
            missing+=before[y*W][0]!=expected;
        }
        if(split==352)Check(missing==1,"original 16:10 scissor reproduces exactly one missing row");
        printf("split=%d scale=%g old missing rows=%u fixed=0\n",split,scale,missing);
    }
}
