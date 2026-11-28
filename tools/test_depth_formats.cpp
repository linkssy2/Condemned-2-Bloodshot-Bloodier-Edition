#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "gpu/depth_formats.h"

namespace {
unsigned checks;
void Check(bool okay, const char* message) {
    ++checks;
    if (!okay) { std::fprintf(stderr, "FAIL %u: %s\n", checks, message); std::exit(1); }
}

// D3D's fixed and floating depth-bias equations. The captured draw has zero slope.
double BiasedDepth(DXGI_FORMAT format, double pixel, float primitive_max, int bias) {
    double unit;
    if (format == DXGI_FORMAT_D24_UNORM_S8_UINT) unit = 1.0 / 16777215.0;
    else {
        Check(format == DXGI_FORMAT_D32_FLOAT_S8X24_UINT, "known floating depth format");
        unit = std::ldexp(1.0, std::ilogb(primitive_max) - 23);
    }
    return std::clamp(pixel + bias * unit, 0.0, 1.0);
}
}

int main() {
    using namespace gpu;
    const auto fixed = DepthViewFormat(0), floating = DepthViewFormat(1);
    Check(fixed == DXGI_FORMAT_D24_UNORM_S8_UINT, "native fixed24 retains fixed precision and bias units");
    Check(DepthResourceFormat(fixed) == DXGI_FORMAT_R24G8_TYPELESS, "fixed depth/stencil resource family");
    Check(DepthReadFormat(fixed) == DXGI_FORMAT_R24_UNORM_X8_TYPELESS, "fixed depth readable as normalized float");
    Check(floating == DXGI_FORMAT_D32_FLOAT_S8X24_UINT, "native float24 keeps existing host format");
    Check(DepthResourceFormat(floating) == DXGI_FORMAT_R32G8X24_TYPELESS, "existing floating resource family");
    Check(DepthReadFormat(floating) == DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS, "existing floating depth read view");
    Check(DepthResourceFormat(DXGI_FORMAT_R8G8B8A8_UNORM) == DXGI_FORMAT_UNKNOWN, "color rejected as depth resource");
    Check(DepthReadFormat(DXGI_FORMAT_UNKNOWN) == DXGI_FORMAT_UNKNOWN, "unknown depth view rejected");

    // Captured triangle970 at the changing gun seam. A near-plane intersection
    // can round to 1 or its float predecessor while the pixel depth barely moves.
    constexpr int bias = 8388608; // Existing host conversion of native offset -0.5.
    constexpr double old_pixel = 0.2265559, new_pixel = 0.2265423;
    const float below = std::nextafter(1.0f, 0.0f);
    double old_float = BiasedDepth(floating, old_pixel, below, bias);
    double new_float = BiasedDepth(floating, new_pixel, 1.0f, bias);
    Check(std::lround((1.0 - old_float) * 255) == 70 && new_float == 1,
          "old floating allocation reproduces captured gray70 to black0 discontinuity");
    double old_fixed = BiasedDepth(fixed, old_pixel, below, bias);
    double new_fixed = BiasedDepth(fixed, new_pixel, 1.0f, bias);
    Check(std::lround((1.0 - old_fixed) * 255) == 70 && std::lround((1.0 - new_fixed) * 255) == 70,
          "fixed allocation keeps both observed frames on the same depth band");
    Check(std::abs((old_fixed - new_fixed) - (old_pixel - new_pixel)) < 1e-12,
          "fixed bias adds no discontinuity to the captured small motion");
    for (int exponent = -20; exponent <= 0; ++exponent) {
        float boundary = std::ldexp(1.0f, exponent);
        float predecessor = std::nextafter(boundary, 0.0f);
        Check(BiasedDepth(fixed, 0.125, predecessor, bias) == BiasedDepth(fixed, 0.125, boundary, bias),
              "fixed bias is independent of primitive depth exponent");
    }
    Check(BiasedDepth(fixed, 0.3, 0.9f, 0) == 0.3, "unbiased depth unchanged");
    Check(BiasedDepth(fixed, 0.3, 0.9f, -bias) == 0, "negative fixed bias clamps to far depth");
    std::printf("depth formats: %u checks passed\n", checks);
}
