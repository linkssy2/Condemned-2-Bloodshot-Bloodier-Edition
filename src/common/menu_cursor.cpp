#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "menu_cursor.h"
#ifdef _WIN32
#include "../../resources/cursor_ids.h"

#include <wincodec.h>
#include <wrl/client.h>
#include <array>
#include <cstring>

namespace condemned2 {
namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT kSize = 48;

HCURSOR CreateCrowCursor() {
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(C2_CROW_CURSOR), RT_RCDATA);
    if (!resource) return nullptr;
    const DWORD length = SizeofResource(module, resource);
    const HGLOBAL loaded = LoadResource(module, resource);
    const auto bytes = static_cast<BYTE*>(LockResource(loaded));
    if (!bytes || !length) return nullptr;

    struct ComScope {
        HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ~ComScope() { if (SUCCEEDED(result)) CoUninitialize(); }
    } com;
    if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) return nullptr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(bytes, length)) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(frame.Get(), kSize, kSize, WICBitmapInterpolationModeFant)) ||
        FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return nullptr;

    std::array<BYTE, kSize * kSize * 4> pixels{};
    if (FAILED(converter->CopyPixels(nullptr, kSize * 4, UINT(pixels.size()), pixels.data()))) return nullptr;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = kSize;
    info.bmiHeader.biHeight = -LONG(kSize);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    const HBITMAP color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color || !bits) { if (color) DeleteObject(color); return nullptr; }
    std::memcpy(bits, pixels.data(), pixels.size());
    std::array<BYTE, kSize / 8 * kSize> mask_bits{};
    for (UINT y = 0; y < kSize; ++y)
        for (UINT x = 0; x < kSize; ++x)
            if (!pixels[(y * kSize + x) * 4 + 3]) mask_bits[y * (kSize / 8) + x / 8] |= BYTE(0x80 >> (x % 8));
    const HBITMAP mask = CreateBitmap(kSize, kSize, 1, 1, mask_bits.data());
    HCURSOR cursor = nullptr;
    if (mask) {
        // The original 1280px sprite's beak tip is at (68,154).
        ICONINFO icon{FALSE, 3, 6, mask, color};
        cursor = static_cast<HCURSOR>(CreateIconIndirect(&icon));
        DeleteObject(mask);
    }
    DeleteObject(color);
    return cursor;
}
}

HCURSOR MenuCursor() {
    struct Cursor {
        HCURSOR handle = CreateCrowCursor();
        ~Cursor() { if (handle) DestroyCursor(handle); }
    };
    static const Cursor cursor;
    return cursor.handle;
}
}
#else
#include "app/app.h"
#include "core/log.h"
namespace condemned2 {
SDL_Cursor* MenuCursor() {
    // The package includes the same crow artwork as the Windows resources.
    // SDL owns cursor conversion; an unavailable asset keeps its standard cursor.
    static SDL_Cursor* cursor=[] {
        auto* surface=SDL_LoadPNG((app::ExeDir()/"dead-crow-cursor.png").c_str());
        if(!surface)return static_cast<SDL_Cursor*>(nullptr);
        auto* scaled=SDL_ScaleSurface(surface,48,48,SDL_SCALEMODE_LINEAR);SDL_DestroySurface(surface);
        if(!scaled)return static_cast<SDL_Cursor*>(nullptr);
        auto* result=SDL_CreateColorCursor(scaled,3,6);SDL_DestroySurface(scaled);
        return result;
    }();
    return cursor;
}
}
#endif
