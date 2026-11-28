// Extracted from the supplied options.gfx shape 120 at 0x4664.
// Source SHA256: 866211d17ac5f33b94745b1aca672dbd93e33ed95011f2eae4bf1494a03f0a88.
// Exact native local pixels; Q stores endpoint x/y and control point cx/cy.
// See evidence/native-options-button-paths.json. No screen-space scaling is included.
#pragma once
namespace condemned2::native_option_shapes {
struct NativePathSegment { char op; float x, y, cx, cy; };
inline constexpr float kCategoryXMin = -122.75f, kCategoryYMin = -16.7f;
inline constexpr float kCategoryXMax = 122.75f, kCategoryYMax = 16.7f;
inline constexpr unsigned char kCategoryRed = 185, kCategoryGreen = 229, kCategoryBlue = 250;
inline constexpr NativePathSegment kSelectedCategory[] = {
    {'M', 122.7f, -2.45f, 0.0f, 0.0f},
    {'L', 122.75f, 14.65f, 0.0f, 0.0f},
    {'Q', 120.7f, 16.7f, 122.75f, 16.7f},
    {'L', -120.9f, 16.7f, 0.0f, 0.0f},
    {'Q', -122.75f, 14.7f, -122.7f, 16.9f},
    {'L', -122.75f, -15.15f, 0.0f, 0.0f},
    {'Q', -121.15f, -16.7f, -122.75f, -16.7f},
    {'L', 108.0f, -16.7f, 0.0f, 0.0f},
    {'Q', 122.7f, -2.45f, 122.55f, -16.75f},
};
} // namespace condemned2::native_option_shapes
