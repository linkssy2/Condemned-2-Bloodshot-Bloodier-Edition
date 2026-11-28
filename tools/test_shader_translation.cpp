// Focused translator diagnostics test; optionally scan the title's shader library.
#include "gpu/shaders.h"
#include "core/log.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
std::vector<std::string> messages;
void Check(bool value, const char* label) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
uint32_t Be32(const unsigned char* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
}
namespace logx {
void Write(Level, const char* format, ...) {
    char message[2048];
    va_list args;
    va_start(args, format);
    std::vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    messages.emplace_back(message);
    std::fprintf(stderr, "%s\n", message);
}
}

int main(int argc, char** argv) {
    gpu::ShaderInfo info;
    uint32_t code[] = {0x00001001, 0x00002000, 0, 50u << 26, 0, 0};
    auto translate = [&](gpu::ShaderStage stage, size_t size) {
        return gpu::TranslateShader(stage, code, size, {}, info);
    };
    auto known = translate(gpu::ShaderStage::Vertex, 6);
    Check(info.unknown == 0 && messages.empty(), "valid empty ALU has no diagnostics");
    struct LegacyHooks : gpu::ShaderHooks {
        std::string Output() const override { return "    // legacy output\n"; }
    } legacy;
    gpu::g_shader_hooks = &legacy;
    Check(translate(gpu::ShaderStage::Pixel, 6).find("// legacy output") != std::string::npos,
          "pixel microcode hook preserves legacy Output override");
    Check(translate(gpu::ShaderStage::Vertex, 6) == known, "pixel output hook leaves vertex source unchanged");
    struct ScopedHooks : gpu::ShaderHooks {
        const uint32_t* expected = nullptr;
        std::string PixelOutput(const uint32_t* words, size_t count) const override {
            Check(words == expected && count == 6, "pixel hook receives exact microcode and size");
            return "    // scoped output\n";
        }
    } scoped;
    scoped.expected = code;
    gpu::g_shader_hooks = &scoped;
    Check(translate(gpu::ShaderStage::Pixel, 6).find("// scoped output") != std::string::npos,
          "pixel output hook participates in shader source cache key");
    Check(translate(gpu::ShaderStage::Vertex, 6) == known, "scoped hook is not called for vertex shaders");
    gpu::g_shader_hooks = nullptr;
    code[3] = 51u << 26;
    translate(gpu::ShaderStage::Vertex, 6);
    Check(info.unknown == 1 && messages.size() == 1, "unsupported scalar counted once");
    Check(messages.back().find("scalar op=51 stage=vs") != std::string::npos &&
          messages.back().find("instruction=1 cf=200000001001 words=CC000000 00000000 00000000") != std::string::npos,
          "unsupported scalar preserves exact instruction and control flow");
    code[3] = (50u << 26) | (1u << 16);
    code[5] = 30u << 24;
    translate(gpu::ShaderStage::Vertex, 6);
    Check(info.unknown == 1 && messages.back().find("vector op=30") != std::string::npos,
          "unsupported vector diagnostic");
    code[0] |= 1u << 16;
    code[3] = 0;
    code[5] = 0;
    translate(gpu::ShaderStage::Pixel, 6);
    Check(info.unknown == 1 && messages.back().find("pixel-vertex-fetch") != std::string::npos,
          "vertex fetch in pixel shader diagnostic");
    code[3] = 2;
    translate(gpu::ShaderStage::Pixel, 6);
    Check(info.unknown == 1 && messages.back().find("fetch op=2") != std::string::npos,
          "unsupported fetch diagnostic");
    translate(gpu::ShaderStage::Vertex, 3);
    Check(info.unknown == 1 && messages.back().find("words=out-of-range") != std::string::npos,
          "truncated exec reports without reading outside code");
    std::puts("PASS: known ALU, scalar/vector/fetch diagnostics and truncated exec");

    if (argc == 2) {
        std::ifstream input(argv[1], std::ios::binary);
        Check(bool(input), "open shader library");
        std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input), {}};
        size_t shaders = 0, unknown_shaders = 0, unknown_ops = 0;
        for (size_t offset = 0; offset + 36 < bytes.size(); offset += 4) {
            auto* header = bytes.data() + offset;
            uint32_t magic = Be32(header);
            if (magic != 0x102A1100 && magic != 0x102A1101) continue;
            size_t info_offset = offset + Be32(header + 24);
            Check(info_offset + 8 <= bytes.size(), "shader info bounds");
            size_t code_offset = offset + Be32(header + 4) + Be32(bytes.data() + info_offset);
            size_t code_bytes = Be32(bytes.data() + info_offset + 4);
            Check(code_bytes % 4 == 0 && code_offset + code_bytes <= bytes.size(), "shader code bounds");
            std::vector<uint32_t> words(code_bytes / 4);
            for (size_t i = 0; i < words.size(); i++) words[i] = Be32(bytes.data() + code_offset + i * 4);
            gpu::TranslateShader(magic & 1 ? gpu::ShaderStage::Vertex : gpu::ShaderStage::Pixel,
                                 words.data(), words.size(), {}, info);
            shaders++;
            if (info.unknown) {
                unknown_shaders++;
                unknown_ops += info.unknown;
                std::printf("CORPUS offset=%zu stage=%s dwords=%zu unknown=%u\n", offset,
                            magic & 1 ? "vs" : "ps", words.size(), info.unknown);
            }
        }
        std::printf("CORPUS shaders=%zu unknown_shaders=%zu unknown_ops=%zu\n", shaders, unknown_shaders, unknown_ops);
        Check(shaders == 1162, "expected complete title shader corpus");
        Check(unknown_ops == 0, "title shader corpus contains no unsupported instructions");
    }
    return 0;
}
