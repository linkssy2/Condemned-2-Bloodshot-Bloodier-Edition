#pragma once
#include "gpu/hdr.h"
#include "app/app.h"
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <chrono>
#include <vector>
#include <cwchar>
namespace gpu {
// Shared Windows output probe for the native DX11 and Vulkan paths.
class NativeHdrMonitor {
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    ComPtr<IDXGIFactory4> factory_;
    uint64_t hdr_probe_time_ = 0;
    HdrState hdr_capability_ = HdrState::Unsupported;
    void Probe() {
    const uint64_t now = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    if (hdr_probe_time_ && now - hdr_probe_time_ < 500) return;
    hdr_probe_time_ = now;
    hdr_capability_ = HdrState::Unsupported;
    if (!factory_ || !factory_->IsCurrent()) {
        ComPtr<IDXGIFactory4> fresh;
        if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&fresh)))) return;
        factory_ = std::move(fresh);
    }
    const HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(app::Window()), MONITOR_DEFAULTTONEAREST);
    DXGI_OUTPUT_DESC1 selected{};
    bool found = false;
    for (UINT a = 0; !found; ++a) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory_->EnumAdapters1(a, &adapter))) break;
        for (UINT o = 0; ; ++o) {
            ComPtr<IDXGIOutput> output;
            if (FAILED(adapter->EnumOutputs(o, &output))) break;
            ComPtr<IDXGIOutput6> output6;
            DXGI_OUTPUT_DESC1 desc{};
            if (SUCCEEDED(output.As(&output6)) && SUCCEEDED(output6->GetDesc1(&desc)) &&
                desc.AttachedToDesktop && desc.Monitor == monitor) {
                selected = desc; found = true; break;
            }
        }
    }
    if (!found) return;
    if (selected.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020) {
        hdr_capability_ = HdrState::Available;
        return;
    }
    UINT32 path_count = 0, mode_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS) return;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr) !=
        ERROR_SUCCESS) return;
    for (UINT32 i = 0; i < path_count; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(name), paths[i].sourceInfo.adapterId,
                       paths[i].sourceInfo.id};
        if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS ||
            std::wcscmp(name.viewGdiDeviceName, selected.DeviceName) != 0) continue;
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 modern{};
        modern.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2, sizeof(modern),
                         paths[i].targetInfo.adapterId, paths[i].targetInfo.id};
        if (DisplayConfigGetDeviceInfo(&modern.header) == ERROR_SUCCESS) {
            if (modern.highDynamicRangeSupported) hdr_capability_ = HdrState::DisabledInSystem;
        } else {
            DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO legacy{};
            legacy.header = {DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof(legacy),
                             paths[i].targetInfo.adapterId, paths[i].targetInfo.id};
            if (DisplayConfigGetDeviceInfo(&legacy.header) == ERROR_SUCCESS && legacy.advancedColorSupported &&
                !legacy.wideColorEnforced) hdr_capability_ = HdrState::DisabledInSystem;
        }
        break;
    }

    }
public:
    HdrState Status() { Probe(); return hdr_capability_; }
};
}
