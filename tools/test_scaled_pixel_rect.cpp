#include "gpu/state.h"
#include <cassert>
#include <cstdio>
int main(){
    unsigned checks=0;
    for(float scale:{.5f,.75f,1.f,1.25f,1.5f,1200.f/720,1.875f,2.f,2.5f,3.f})
        for(int split=1;split<720;++split) {
            const auto first=gpu::ScaledPixelRect({0,0,1280,split},scale);
            const auto second=gpu::ScaledPixelRect({0,split,1280,720},scale);
            assert(first.y2==second.y1);
            for(int row=first.y2-1;row<=first.y2;++row) {
                assert((row<first.y2)==(row+.5f<split*scale));++checks;
            }
        }
    // Truncating 352*(1200/720) previously dropped a raster-covered pixel.
    assert(gpu::ScaledPixelRect({0,0,1280,352},1200.f/720).y2==587);
    printf("PASS %u scaled scissor pixel-coverage checks\n",checks);
}
