#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <array>
#include <cstdio>
#include <cstring>
#include "../src/common/menu_cursor.h"
#include "../resources/cursor_ids.h"

namespace {
int checks = 0, failures = 0;
bool Check(bool value, const char* message) {
    ++checks;
    if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s (Win32=%lu)\n", message, GetLastError()); }
    return value;
}
}

int main(int argc, char** argv) {
    const bool mta = argc > 1 && std::strcmp(argv[1], "--mta") == 0;
    const HRESULT initialized = mta ? CoInitializeEx(nullptr, COINIT_MULTITHREADED) : S_FALSE;
    if (mta && !Check(SUCCEEDED(initialized), "initialize pre-existing MTA")) return 1;
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(C2_CROW_CURSOR), RT_RCDATA);
    Check(resource != nullptr, "production PNG resource embedded");
    const auto bytes = resource ? static_cast<const unsigned char*>(LockResource(LoadResource(module, resource))) : nullptr;
    constexpr unsigned char png[] = {137,80,78,71,13,10,26,10};
    Check(bytes && SizeofResource(module, resource) > sizeof(png) && std::memcmp(bytes, png, sizeof(png)) == 0,
          "resource contains PNG bytes");

    const HCURSOR cursor = condemned2::MenuCursor();
    if (Check(cursor != nullptr, "production WIC decode creates cursor")) {
        Check(condemned2::MenuCursor() == cursor && condemned2::MenuCursor() == cursor, "cursor handle is cached");
        ICONINFO icon{};
        if (Check(GetIconInfo(cursor, &icon) != FALSE, "retrieve cursor bitmaps")) {
            Check(!icon.fIcon, "handle is a cursor");
            Check(icon.xHotspot == 3 && icon.yHotspot == 6, "beak hotspot is3,6");
            BITMAP color{}, mask{};
            const bool color_ok = GetObjectW(icon.hbmColor, sizeof(color), &color) == sizeof(color);
            const bool mask_ok = GetObjectW(icon.hbmMask, sizeof(mask), &mask) == sizeof(mask);
            Check(color_ok && color.bmWidth == 48 && color.bmHeight == 48 && color.bmBitsPixel == 32,
                  "color bitmap is48x48 BGRA");
            Check(mask_ok && mask.bmWidth == 48 && mask.bmHeight == 48 && mask.bmBitsPixel == 1,
                  "AND mask is48x48 monochrome");
            const HDC dc = CreateCompatibleDC(nullptr);
            if (Check(dc != nullptr, "create memory DC")) {
                BITMAPINFO info{};
                info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth = 48; info.bmiHeader.biHeight = -48;
                info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
                std::array<unsigned char, 48 * 48 * 4> pixels{};
                const bool read_color = GetDIBits(dc, icon.hbmColor, 0, 48, pixels.data(), &info, DIB_RGB_COLORS) == 48;
                Check(read_color, "read actual native cursor color pixels");
                struct MonoInfo { BITMAPINFOHEADER header; RGBQUAD palette[2]; } mono{};
                mono.header = info.bmiHeader; mono.header.biBitCount = 1;
                std::array<unsigned char, 8 * 48> mask_pixels{};
                const bool read_mask = GetDIBits(dc, icon.hbmMask, 0, 48, mask_pixels.data(),
                    reinterpret_cast<BITMAPINFO*>(&mono), DIB_RGB_COLORS) == 48;
                Check(read_mask, "read actual native cursor AND mask");
                if (read_color && read_mask) {
                    unsigned transparent = 0, opaque = 0, partial = 0, bad_premult = 0, bad_mask = 0;
                    unsigned peak_alpha = 0, solid = 0;
                    unsigned nearest_distance2 = 48 * 48 * 2, nearest_x = 0, nearest_y = 0;
                    for (unsigned y = 0; y < 48; ++y) for (unsigned x = 0; x < 48; ++x) {
                        const unsigned i = (y * 48 + x) * 4, a = pixels[i + 3];
                        transparent += a == 0; opaque += a == 255; partial += a > 0 && a < 255;
                        if (a > peak_alpha) peak_alpha = a;
                        solid += a >= 240;
                        const int dx = int(x) - 3, dy = int(y) - 6;
                        if (a && unsigned(dx * dx + dy * dy) < nearest_distance2) {
                            nearest_distance2 = unsigned(dx * dx + dy * dy); nearest_x = x; nearest_y = y;
                        }
                        bad_premult += pixels[i] > a || pixels[i + 1] > a || pixels[i + 2] > a;
                        const bool bit = (mask_pixels[y * 8 + x / 8] & (0x80 >> (x % 8))) != 0;
                        bad_mask += bit != (a == 0);
                    }
                    Check(transparent > 128, "transparent canvas survives scaling");
                    Check(solid > 32, "nearly opaque crow body survives scaling");
                    Check(partial > 0, "antialiased alpha edges survive scaling");
                    Check(bad_premult == 0, "all BGRA channels are premultiplied by alpha");
                    Check(bad_mask == 0, "AND mask matches zero-alpha pixels");
                    Check(nearest_distance2 <= 2, "beak hotspot touches visible cursor within one diagonal pixel");
                    std::printf("pixels: transparent=%u opaque=%u partial=%u alpha240plus=%u peak_alpha=%u premult_errors=%u mask_errors=%u\n",
                                transparent, opaque, partial, solid, peak_alpha, bad_premult, bad_mask);
                    std::printf("hotspot: at=(3,6) alpha=%u nearest_visible=(%u,%u) distance_squared=%u\n",
                                unsigned(pixels[(6 * 48 + 3) * 4 + 3]), nearest_x, nearest_y, nearest_distance2);
                }
                DeleteDC(dc);
            }
            if (icon.hbmColor) DeleteObject(icon.hbmColor);
            if (icon.hbmMask) DeleteObject(icon.hbmMask);
        }
    }
    if (mta && SUCCEEDED(initialized)) CoUninitialize();
    std::printf("%s: %d native cursor checks (%s); no cursor installed or desktop window created\n",
                failures ? "FAIL" : "PASS", checks, mta ? "existing MTA" : "production COM initialization");
    return failures ? 1 : 0;
}
