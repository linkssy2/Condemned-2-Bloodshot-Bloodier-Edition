#include "gps_prompt_shader.h"
#include "gps_prompt_font.h"
#include "input.h"
#include <algorithm>
#include <array>
#include <sstream>

namespace condemned2 {
namespace { GpsSnapshotReader snapshot_reader = nullptr; }
void SetGpsPromptSnapshotReader(GpsSnapshotReader reader) { snapshot_reader = reader; }
bool GpsPromptProgram(const uint32_t* code, size_t dwords) {
    // Native yeti.shaderlib PS container 0x9670C: exact F3 draw 211 program.
    if (!code || dwords != 15) return false;
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < dwords; ++i)
        for (int shift = 24; shift >= 0; shift -= 8)
            hash = (hash ^ uint8_t(code[i] >> shift)) * 1099511628211ull;
    return hash == 0xEC6BD4A57C8038E0ull;
}
bool GpsPromptTexture(const xenos::TextureFetch& t) {
    return t.base && t.dimension == xenos::Dimension::D2 && t.depth == 1 &&
        t.format == xenos::TexFormat::k_DXT1 && t.width == 256 && t.height == 512;
}
void DecodeGpsPromptTexture(const xenos::TextureFetch& t, uint32_t face, uint32_t level,
                            const std::vector<uint8_t>& rows, uint32_t pitch, uint8_t& flags) {
    if (face || level) return;
    flags &= ~kGpsPromptTexture;
    if (!GpsPromptTexture(t) || pitch != 512 || rows.size() != 65536) return;
    uint64_t hash = 14695981039346656037ull;
    for (uint8_t byte : rows) hash = (hash ^ byte) * 1099511628211ull;
    // Full untiled, endian-normalized BC1 level; no guest-address identity.
    if (hash == 0x6BD47BF34FAC9911ull) flags |= kGpsPromptTexture;
}
void FillGpsPromptConstants(float* constants) {
    GpsPromptSnapshot snapshot;
    snapshot.device = PromptDevice::Controller;
    if (snapshot_reader) snapshot = snapshot_reader();
    for (size_t i = 0; i < 3; ++i) {
        uint32_t packed = 0;
        for (size_t j = 0; j < 3; ++j) {
            const uint32_t key = snapshot.keys[i * 3 + j];
            packed |= (key < 256 ? key : 0) << (j * 8);
        }
        // uint24 is exactly representable; avoid NaN/subnormal bit patterns.
        constants[i] = float(packed);
    }
    constants[3] = snapshot.device == PromptDevice::KeyboardMouse ? 1.f : 0.f;
}
namespace {
std::string KeyLabel(uint32_t key) {
    switch (key) {
    case 1: return "LMB";
    case 2: return "RMB";
    case 4: return "MMB";
    case 5: return "Mouse 4";
    case 6: return "Mouse 5";
    default: break;
    }
    std::string label = InputKeyName(key);
    if (label.empty() || label.size() > 32 ||
        std::any_of(label.begin(), label.end(), [](unsigned char c) { return c < 32 || c > 126; }))
        label = "Key " + std::to_string(key);
    return label;
}
std::string Labels() {
    std::ostringstream code;
    std::array<uint32_t, 256> offsets{}, lengths{};
    std::vector<uint32_t> letters;
    for (uint32_t key = 0; key < 256; ++key) {
        const auto label = KeyLabel(key);
        offsets[key] = uint32_t(letters.size()); lengths[key] = uint32_t(label.size());
        for (unsigned char c : label) letters.push_back(c);
    }
    auto array = [&](const char* name, const auto& data) {
        code << "static const uint " << name << '[' << data.size() << "]={";
        for (size_t i = 0; i < data.size(); ++i) code << (i ? "," : "") << data[i];
        code << "};\n";
    };
    array("c2GpsLabelOffset", offsets); array("c2GpsLabelLength", lengths); array("c2GpsLetters", letters);
    return code.str();
}
}
std::string GpsPromptDeclarations() {
    // Immutable shader text: use the same face and key names as native PC prompts.
    static const std::string source = GpsPromptFontHlsl() + Labels() + R"(
uint c2GpsKey(uint action) {
    uint packed = uint(g_ext[action / 3]);
    return (packed >> ((action % 3) * 8)) & 255;
}
float c2GpsText(uint key, float2 position, float2 center, float2 available) {
    uint offset = c2GpsLabelOffset[key];
    uint length = c2GpsLabelLength[key];
    float width = 0;
    for (uint i = 0; i < length; ++i) width += c2GpsAdvance(c2GpsLetters[offset + i]);
    float scale = min(available.x / max(width, 1.0), available.y / 24.0);
    float2 pixel = (position - center) / scale + float2(width * 0.5, 12.0);
    float coverage = 0;
    for (uint i = 0; i < length; ++i) {
        uint ch = c2GpsLetters[offset + i];
        coverage = max(coverage, c2GpsGlyph(ch, pixel));
        pixel.x -= c2GpsAdvance(ch);
    }
    return coverage;
}
bool c2GpsInside(float2 p, float4 box) {
    return all(p >= box.xy) && all(p < box.zw);
}
float4 c2GpsCap(float4 background, float2 p, float2 center, float2 halfSize, uint action) {
    float2 distance = abs(p - center) - halfSize;
    float edge = max(distance.x, distance.y);
    float aa = max(max(fwidth(p.x), fwidth(p.y)), 0.5);
    if (edge > aa) return background;
    float cover = 1.0 - smoothstep(-aa, aa, edge);
    float border = smoothstep(-2.0 - aa, -2.0 + aa, edge);
    float3 cap = lerp(float3(0.015,0.06,0.075),float3(0.16,0.67,0.75),border);
    float text = c2GpsText(c2GpsKey(action), p, center, halfSize * 2.0 - float2(6,4));
    cap = lerp(cap,float3(0.83,0.98,1.0),text);
    return lerp(background,float4(cap,1),cover);
}
)";
    return source;
}
std::string GpsPromptShader(uint32_t texture) {
    // Only the baked controller glyphs change. The cyan arrows, waypoint/floor
    // icons, border and native material operations after this fetch stay intact.
    std::string source = R"(
if (g_ext.w == 1.0) {
    float2 c2GpsPoint = uv * float2(256,512);
    bool c2GpsErase = c2GpsInside(c2GpsPoint,float4(80,46,174,125)) ||
        c2GpsInside(c2GpsPoint,float4(82,157,175,234)) ||
        c2GpsInside(c2GpsPoint,float4(46,246,132,324)) ||
        c2GpsInside(c2GpsPoint,float4(25,343,148,396)) ||
        c2GpsInside(c2GpsPoint,float4(25,430,148,484));
    if (c2GpsErase) {
)";
    source += "        ft = t" + std::to_string(texture) + ".SampleLevel(s" + std::to_string(texture) +
        ",float2(20.0/256.0,uv.y),0);\n";
    source += R"(
    }
    ft = c2GpsCap(ft,c2GpsPoint,float2(126,60),float2(15,13),0);
    ft = c2GpsCap(ft,c2GpsPoint,float2(126,109),float2(15,13),1);
    ft = c2GpsCap(ft,c2GpsPoint,float2(97,85),float2(14,13),2);
    ft = c2GpsCap(ft,c2GpsPoint,float2(156,85),float2(14,13),3);
    ft = c2GpsCap(ft,c2GpsPoint,float2(130,176),float2(43,16),4);
    ft = c2GpsCap(ft,c2GpsPoint,float2(130,213),float2(43,16),5);
    ft = c2GpsCap(ft,c2GpsPoint,float2(88,285),float2(38,29),6);
    ft = c2GpsCap(ft,c2GpsPoint,float2(86,369),float2(56,23),7);
    ft = c2GpsCap(ft,c2GpsPoint,float2(86,457),float2(56,23),8);
}
)";
    return source;
}
}
