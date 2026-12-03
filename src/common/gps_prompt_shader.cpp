#include "gps_prompt_shader.h"
#include "gps_prompt_font.h"
#include "controller_prompt_art.h"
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
    constants[3] = snapshot.device == PromptDevice::KeyboardMouse ? 1.f :
        snapshot.family == input::PadFamily::PlayStation ? 2.f :
        snapshot.family == input::PadFamily::Nintendo ? 3.f : 0.f;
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
std::string ControllerArtwork() {
    constexpr std::array buttons{ControllerPromptButton::StickLeft, ControllerPromptButton::StickRight,
        ControllerPromptButton::A, ControllerPromptButton::RightShoulder, ControllerPromptButton::LeftShoulder};
    std::array<uint32_t,10> offsets{}, sizes{};
    std::vector<uint32_t> pixels;
    size_t index=0;
    for (auto family : {input::PadFamily::PlayStation, input::PadFamily::Nintendo}) {
        for (auto button : buttons) {
            const auto art=ControllerPromptPixels(ControllerPromptToken(family,button));
            offsets[index]=uint32_t(pixels.size());
            if (!art.rgba || !art.width || !art.height) { ++index; continue; }
            const float scale=std::min(1.f,32.f/std::max(art.width,art.height));
            const uint32_t width=std::max(1u,uint32_t(art.width*scale)),height=std::max(1u,uint32_t(art.height*scale));
            sizes[index++]=width | height<<8;
            uint32_t word=0;
            for (uint32_t p=0;p<width*height;++p) {
                // Four-bit premultiplied color keeps the ten small native
                // bitmap silhouettes in 20 KiB at most, without GPU resources.
                const uint32_t x=std::min(uint32_t((p%width+.5f)*art.width/width),uint32_t(art.width-1));
                const uint32_t y=std::min(uint32_t((p/width+.5f)*art.height/height),uint32_t(art.height-1));
                const auto* rgba=art.rgba+4*(y*art.width+x);
                const uint32_t alpha=(rgba[3]+8)/17;
                uint32_t packed=alpha<<12;
                for (uint32_t channel=0;channel<3;++channel)
                    packed|=((uint32_t(rgba[channel])*rgba[3]+2167)/4335)<<(channel*4);
                word|=packed<<((p%2)*16);
                if (p%2 || p+1==width*height) { pixels.push_back(word); word=0; }
            }
        }
    }
    if(pixels.empty()) pixels.push_back(0);
    std::ostringstream code;
    auto array=[&](const char* name,const auto& values) {
        code<<"static const uint "<<name<<'['<<values.size()<<"]={";
        for(size_t i=0;i<values.size();++i)code<<(i?",":"")<<values[i]<<'u';
        code<<"};\n";
    };
    array("c2GpsControllerOffset",offsets); array("c2GpsControllerSize",sizes);
    // DX11 allocates an indexable literal register per array element. Pack
    // four words per element to retain the artwork within its 4096 limit.
    pixels.resize((pixels.size()+3)/4*4,0);
    code<<"static const uint4 c2GpsControllerPixels["<<pixels.size()/4<<"]={";
    for(size_t i=0;i<pixels.size();i+=4)
        code<<(i?",":"")<<"uint4("<<pixels[i]<<"u,"<<pixels[i+1]<<"u,"<<pixels[i+2]<<"u,"<<pixels[i+3]<<"u)";
    code<<"};\n";
    uint32_t available=0;
    for(size_t family=0;family<2;++family)
        if(std::all_of(sizes.begin()+family*5,sizes.begin()+(family+1)*5,[](uint32_t size){return size!=0;})) available|=1u<<family;
    code<<"static const uint c2GpsControllerAvailable="<<available<<"u;\n";
    return code.str();
}
}
std::string GpsPromptDeclarations() {
    // Immutable shader text: use the same face and key names as native PC prompts.
    static const std::string source = GpsPromptFontHlsl() + Labels() + ControllerArtwork() + R"(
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
float4 c2GpsControllerPixel(uint icon, int2 p) {
    uint packedSize=c2GpsControllerSize[icon];
    int2 size=int2(packedSize&255,packedSize>>8);
    if (any(p<0) || any(p>=size)) return 0;
    uint pixel=uint(p.y*size.x+p.x);
    uint word=c2GpsControllerOffset[icon]+pixel/2;
    uint packed=c2GpsControllerPixels[word/4][word%4]>>((pixel%2)*16);
    return float4(packed&15,(packed>>4)&15,(packed>>8)&15,(packed>>12)&15)/15.0;
}
float4 c2GpsControllerIcon(float4 background, float2 p, float4 box, uint action) {
    if (!c2GpsInside(p,box)) return background;
    uint icon=(uint(g_ext.w)-2)*5+action;
    uint packedSize=c2GpsControllerSize[icon];
    float2 size=float2(packedSize&255,packedSize>>8);
    if (any(size==0)) return background;
    float scale=min((box.z-box.x)/size.x,(box.w-box.y)/size.y);
    float2 pixel=(p-(box.xy+box.zw)*0.5)/scale+size*0.5-0.5;
    int2 whole=int2(floor(pixel));float2 blend=frac(pixel);
    float4 top=lerp(c2GpsControllerPixel(icon,whole),c2GpsControllerPixel(icon,whole+int2(1,0)),blend.x);
    float4 bottom=lerp(c2GpsControllerPixel(icon,whole+int2(0,1)),c2GpsControllerPixel(icon,whole+int2(1,1)),blend.x);
    float4 color=lerp(top,bottom,blend.y);
    return float4(color.rgb+background.rgb*(1-color.a),color.a+background.a*(1-color.a));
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
if (g_ext.w == 1.0 || (g_ext.w == 2.0 && (c2GpsControllerAvailable & 1u)) ||
    (g_ext.w == 3.0 && (c2GpsControllerAvailable & 2u))) {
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
    if (g_ext.w == 1.0) {
    ft = c2GpsCap(ft,c2GpsPoint,float2(126,60),float2(15,13),0);
    ft = c2GpsCap(ft,c2GpsPoint,float2(126,109),float2(15,13),1);
    ft = c2GpsCap(ft,c2GpsPoint,float2(97,85),float2(14,13),2);
    ft = c2GpsCap(ft,c2GpsPoint,float2(156,85),float2(14,13),3);
    ft = c2GpsCap(ft,c2GpsPoint,float2(130,176),float2(43,16),4);
    ft = c2GpsCap(ft,c2GpsPoint,float2(130,213),float2(43,16),5);
    ft = c2GpsCap(ft,c2GpsPoint,float2(88,285),float2(38,29),6);
    ft = c2GpsCap(ft,c2GpsPoint,float2(86,369),float2(56,23),7);
    ft = c2GpsCap(ft,c2GpsPoint,float2(86,457),float2(56,23),8);
    } else {
        ft = c2GpsControllerIcon(ft,c2GpsPoint,float4(80,46,174,125),0);
        ft = c2GpsControllerIcon(ft,c2GpsPoint,float4(82,157,175,234),1);
        ft = c2GpsControllerIcon(ft,c2GpsPoint,float4(46,246,132,324),2);
        ft = c2GpsControllerIcon(ft,c2GpsPoint,float4(25,343,148,396),3);
        ft = c2GpsControllerIcon(ft,c2GpsPoint,float4(25,430,148,484),4);
    }
}
)";
    return source;
}
}
