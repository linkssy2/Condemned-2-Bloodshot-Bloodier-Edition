#include "gpu/imgui_native.h"
#include "gpu/compiler.h"
#include <atomic>
#include <cstring>
#include <string>
#include <vector>

namespace {
class Blob final : public ID3DBlob {
    std::atomic<ULONG> refs_{1};
    std::vector<uint8_t> bytes_;
public:
    explicit Blob(std::vector<uint8_t> bytes) : bytes_(std::move(bytes)) {}
    HRESULT QueryInterface(REFIID id, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!IsEqualGUID(id, __vkd3d_uuidof<IUnknown>()) && !IsEqualGUID(id, __vkd3d_uuidof<ID3DBlob>())) return E_NOINTERFACE;
        *out = this; AddRef(); return S_OK;
    }
    ULONG AddRef() override { return ++refs_; }
    ULONG Release() override { auto n = --refs_; if (!n) delete this; return n; }
    void* GetBufferPointer() override { return bytes_.data(); }
    SIZE_T GetBufferSize() override { return bytes_.size(); }
};
}
HRESULT ImGuiNativeCompile(const void* source, size_t bytes, const char* profile, ID3DBlob** output) {
    if (!source || !profile || !output) return E_INVALIDARG;
    *output = nullptr;
    const wchar_t* target = !std::strcmp(profile, "vs_5_0") ? L"vs_6_0" :
                            !std::strcmp(profile, "ps_5_0") ? L"ps_6_0" : nullptr;
    if (!target) return E_INVALIDARG;
    std::vector<uint8_t> dxil;
    if (!gpu::CompileHlsl(std::string(static_cast<const char*>(source), bytes), target, dxil)) return E_FAIL;
    *output = new Blob(std::move(dxil));
    return S_OK;
}
