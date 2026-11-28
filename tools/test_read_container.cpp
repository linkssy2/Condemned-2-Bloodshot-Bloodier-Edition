// Address regression tests around the unchanged production ReadContainer/ReadWords bodies.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "test_layout.h"

namespace xdk { constexpr uint32_t kUnknown = 0xFFFFFFFFu; }
namespace gpu {
enum class ShaderStage { Vertex, Pixel };
struct Shader {};
}
struct ShaderEntry {
    gpu::Shader* shader = nullptr;
    std::vector<uint32_t> elements, outputs;
    int8_t vpos = -1;
};
static std::array<uint8_t, 0x10000> memory;
static unsigned passed, failed;
static uint32_t ReadBe(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
static uint32_t R32(uint32_t at) {
    if (at > memory.size() - 4) { std::fprintf(stderr, "out-of-bounds R32 %08X\n", at); std::exit(2); }
    return ReadBe(memory.data() + at);
}
static void Write(uint32_t at, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) memory.at(at + i) = uint8_t(value >> (24 - i * 8));
}
struct CaptureBackend {
    unsigned calls = 0;
    gpu::ShaderStage stage{};
    gpu::Shader shader;
    std::vector<uint32_t> code;
    gpu::Shader* CreateShader(gpu::ShaderStage s, const uint32_t* words, size_t size) {
        ++calls;
        stage = s;
        code.assign(words, words + size);
        return &shader;
    }
} backend;
static CaptureBackend* Backend() { return &backend; }

#include "production_read_container.inc"

static void Check(bool ok, const std::string& label) {
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", label.c_str());
    ok ? ++passed : ++failed;
}
static void Reset() { memory.fill(0); backend = {}; }
static void Header(uint32_t offset, bool vertex) {
    constexpr uint32_t c = 0x1000, info = 0x1080;
    Write(c, XDK_Shader_Magic << 8 | uint32_t(vertex));
    Write(c + 4, 0x200);
    Write(c + XDK_Shader_Info, info - c);
    if constexpr (XDK_ShaderInfo_Code != xdk::kUnknown) {
        Write(info + XDK_ShaderInfo_Code, offset);
        Write(info + XDK_ShaderInfo_CodeSize, 12);
    } else {
        Write(c + XDK_Shader_CodeSize, 12);
    }
}
static void Case(const char* label, uint32_t object, uint32_t offset, uint32_t expected_at, bool vertex) {
    Reset();
    Header(offset, vertex);
    // Prefixes are deliberately valid readable memory but are not the requested shader.
    for (uint32_t at : {0x1200u, 0x1240u, 0x1280u, 0x4000u, 0x4040u, 0x4080u}) {
        Write(at, 0xBAD00000u | at);
        Write(at + 4, 0xBAD10000u | at);
        Write(at + 8, 0xBAD20000u | at);
    }
    const std::vector<uint32_t> expected{0x11223344, 0x55667788, 0x99AABBCC};
    for (unsigned i = 0; i < expected.size(); ++i) Write(expected_at + i * 4, expected[i]);
    ShaderEntry entry;
    bool read = ReadContainer(0x1000, object, vertex, entry);
    Check(read && backend.calls == 1 && backend.code == expected && entry.shader == &backend.shader &&
          backend.stage == (vertex ? gpu::ShaderStage::Vertex : gpu::ShaderStage::Pixel), label);
}
static void Guards() {
    for (unsigned test = 0; test < 3; ++test) {
        Reset();
        Header(0x40, false);
        if (test == 0) Write(0x1000, 0);
        if (test == 1) Write(0x1004, 0x100001);
        if (test == 2) {
            if constexpr (XDK_ShaderInfo_Code != xdk::kUnknown) Write(0x1080 + XDK_ShaderInfo_CodeSize, 0x100001);
            else Write(0x1000 + XDK_Shader_CodeSize, 0x100001);
        }
        ShaderEntry entry;
        Check(!ReadContainer(0x1000, 0x4000, false, entry) && backend.calls == 0,
              std::string("rejection guard ") + (test == 0 ? "magic" : test == 1 ? "virtual size" : "code size"));
    }
}
static void AssetCases(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) { std::fprintf(stderr, "cannot read shader fixture\n"); std::exit(2); }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), {});
    // Independently inspected archive offsets; these include both stages and offsets 0x40/0x80.
    struct Sample { uint32_t container, virtual_size, physical_size, code, bytes; bool vertex; };
    const Sample samples[] = {
        {0xCD58, 0x148, 0xB8, 0xCEE0, 0x78, false},
        {0x10C3C, 0x18C, 0x148, 0x10E08, 0x108, true},
        {0x1541C, 0x128, 0x404, 0x155C4, 0x384, false},
    };
    for (const auto& sample : samples) {
        if (uint64_t(sample.code) + sample.bytes > data.size()) std::exit(2);
        std::vector<uint32_t> expected;
        for (uint32_t i = 0; i < sample.bytes; i += 4) expected.push_back(ReadBe(data.data() + sample.code + i));
        for (bool object : {false, true}) {
            Reset();
            auto from = data.begin() + sample.container;
            std::copy_n(from, sample.virtual_size + sample.physical_size, memory.begin() + 0x1000);
            if (object) std::copy_n(from + sample.virtual_size, sample.physical_size, memory.begin() + 0x4000);
            ShaderEntry entry;
            bool ok = ReadContainer(0x1000, object ? 0x4000 : 0, sample.vertex, entry);
            char label[128];
            std::snprintf(label, sizeof(label), "archive %X %s", sample.container, object ? "object" : "contiguous");
            Check(ok && backend.calls == 1 && backend.code == expected, label);
        }
    }
}
int main(int argc, char** argv) {
    if constexpr (XDK_ShaderInfo_Code != xdk::kUnknown) {
        Case("object offset 0x40 pixel", 0x4000, 0x40, 0x4040, false);
        Case("object offset 0x80 vertex", 0x4000, 0x80, 0x4080, true);
        Case("object zero offset", 0x4000, 0, 0x4000, false);
        Case("contiguous offset 0x40 vertex", 0, 0x40, 0x1240, true);
        Case("contiguous offset 0x80 pixel", 0, 0x80, 0x1280, false);
        Case("contiguous zero offset", 0, 0, 0x1200, true);
        if (argc == 2) AssetCases(argv[1]);
    } else {
        Case("legacy object physical block", 0x4000, 0, 0x4000, false);
        Case("legacy contiguous physical block", 0, 0, 0x1200, true);
    }
    Guards();
    std::printf("%u passed, %u failed\n", passed, failed);
    return failed ? 1 : 0;
}
