#pragma once
#include "gpu/native_d3d12.h"
#include "gpu/native_event.h"

// Narrow adapters used only by the generated native ImGui DX12 backend.
HRESULT ImGuiNativeCompile(const void* source, size_t bytes, const char* profile, ID3DBlob** output);
#ifndef _countof
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#endif
