#include "afterimage_shader.h"
#include "ambient_occlusion.h"
#include "hdr_scene.h"
#include "gps_prompt_shader.h"
#include "gpu/ext.h"
#include "core/log.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {
constexpr uint64_t kHistoryTarget = 0x4332414654455249ull;
constexpr DXGI_FORMAT kHistoryFormat = DXGI_FORMAT_R32G32B32A32_FLOAT;
bool MotionProgram(const uint32_t* code, size_t dwords) {
    // Own-TU yeti.shaderlib motion_blend PS, container 0x21A8C: every word.
    if (!code || dwords != 171) return false;
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < dwords; ++i)
        for (int shift = 24; shift >= 0; shift -= 8)
            hash = (hash ^ uint8_t(code[i] >> shift)) * 1099511628211ull;
    return hash == 0x588AB6418675A652ull;
}
bool SameSurface(const gpu::Surface& a, const gpu::Surface& b) {
    return a.base == b.base && a.format == b.format && a.samples == b.samples && a.pitch == b.pitch;
}
uint32_t ReadBE(const uint8_t* p) {
    uint32_t value; std::memcpy(&value, p, sizeof(value)); return __builtin_bswap32(value);
}
xenos::TextureFetch Fetch(const gpu::State& state, uint32_t index) {
    uint32_t words[6];
    for (size_t i = 0; i < 6; ++i) words[i] = ReadBE(state.fetch + (index * 6 + i) * 4);
    return xenos::DecodeTextureFetch(words);
}
class Afterimage final : public gpu::Extension, public gpu::ShaderHooks {
    condemned2::AmbientOcclusion ao_;
    condemned2::HdrScene hdr_;
    using Clock = std::chrono::steady_clock;
    bool supported_ = false, motion_ = false, drawing_ = false, seeded_ = false;
    bool copy_back_ = false, failed_history_ = false, trace_ = false;
    bool gps_draw_ = false;
    gpu::Surface surface_{};
    uint32_t width_ = 0, height_ = 0, history_ = 0, current_ = 0;
    float exponent_ = 1, elapsed_ = 1.f / 60, last_weight_ = -1;
    unsigned trace_count_ = 0;
    Clock::time_point previous_{};
    bool Selected(const gpu::Surface& sf, bool depth) const {
        return !depth && SameSurface(sf, surface_) && (motion_ || (!drawing_ && copy_back_));
    }
    void Failure(const char* reason) {
        if (supported_) LOGR("afterimage: precision disabled: %s; using native history", reason);
        supported_ = false;
    }
public:
    explicit Afterimage(int (*quality_reader)()) : ao_(quality_reader) {}
    const gpu::ShaderHooks* Shaders() const override { return this; }
    bool SupportsPortableDraws() const override { return true; }
    void PortableDraw(const gpu::State& s, const uint32_t* code, size_t dwords, const gpu::ShaderInfo& info,
                      const std::function<uint8_t(const uint32_t*, const xenos::TextureFetch&)>& decoded,
                      gpu::ShaderOptions& options, float* ext) override {
        if (!s.fetch || info.textures.size() != 1 || info.exports != 1 || info.writes_depth ||
            !condemned2::GpsPromptProgram(code, dwords)) return;
        uint32_t words[6];
        for (size_t i = 0; i < 6; ++i) words[i] = ReadBE(s.fetch + (info.textures[0].fetch * 6 + i) * 4);
        const auto texture = xenos::DecodeTextureFetch(words);
        if (!condemned2::GpsPromptTexture(texture)) return;
        if (!(decoded(words, texture) & condemned2::kGpsPromptTexture)) return;
        options.tex_flags[0] |= condemned2::kGpsPromptTexture;
        condemned2::FillGpsPromptConstants(ext);
    }
    bool ChangesTextures() const override { return gps_draw_; }
    std::string Declarations(gpu::ShaderStage stage, const gpu::ShaderOptions& options) const override {
        if (stage == gpu::ShaderStage::Pixel)
            for (uint8_t flag : options.tex_flags)
                if (flag & condemned2::kGpsPromptTexture) return condemned2::GpsPromptDeclarations();
        return {};
    }
    std::string Fetched(uint32_t texture, uint8_t flags) const override {
        return flags & condemned2::kGpsPromptTexture ? condemned2::GpsPromptShader(texture) : std::string();
    }
    void Decoded(const xenos::TextureFetch& texture, uint32_t face, uint32_t level,
                 const std::vector<uint8_t>& rows, uint32_t pitch, uint8_t& flags) override {
        condemned2::DecodeGpsPromptTexture(texture, face, level, rows, pitch, flags);
    }
    void Sampled(const xenos::TextureFetch& texture, bool resolve, uint8_t decoded, uint8_t& flags) override {
        if (gps_draw_ && !resolve && condemned2::GpsPromptTexture(texture))
            flags |= decoded & condemned2::kGpsPromptTexture;
    }
    void Reset(gpu::Context& context) override {
        ao_.Reset(context);
        ResetScene(context);
    }
    void ResetScene(gpu::SceneContext& context) override {
        ao_.ResetScene();
        hdr_.Reset(context);
        gps_draw_ = false;
        motion_ = drawing_ = seeded_ = copy_back_ = failed_history_ = false;
        surface_ = {}; width_ = height_ = history_ = current_ = 0;
        previous_ = {}; exponent_ = 1; elapsed_ = 1.f / 60; last_weight_ = -1;
        trace_ = diag::Requested("C2_INPUT_TRACE");
        supported_ = context.SupportsSceneFormat(kHistoryFormat);
        LOGR("afterimage: FP32 history %s; native 60 Hz strength reference, alpha remains byte-valued",
             supported_ ? "available" : "unsupported (native fallback)");
    }
    void BeginDraw(const gpu::State& s, const uint32_t* code, size_t dwords, const gpu::ShaderInfo* info) override {
        hdr_.Begin(s, code, dwords, info);
        drawing_ = true; motion_ = seeded_ = false;
        gps_draw_ = s.fetch && info && info->textures.size() == 1 && info->exports == 1 &&
            !info->writes_depth && condemned2::GpsPromptProgram(code, dwords) &&
            condemned2::GpsPromptTexture(Fetch(s, info->textures[0].fetch));
        if (!supported_ || !MotionProgram(code, dwords) || !info || info->exports != 1 ||
            info->writes_depth || info->textures.size() != 3 || !s.fetch || !s.consts ||
            (s.Reg(gpu::kRbDepthControl) & 7) || s.Reg(gpu::kRbColorMask) != 15) return;
        const uint32_t ci = s.Reg(gpu::kRbColorInfo), si = s.Reg(gpu::kRbSurfaceInfo);
        if (((ci >> 16) & 15) != 0) return;
        const auto current = Fetch(s, info->textures[0].fetch);
        const auto history = Fetch(s, info->textures[2].fetch);
        if (!current.base || !history.base || current.base == history.base ||
            current.format != xenos::TexFormat::k_8_8_8_8 || history.format != current.format ||
            current.dimension != xenos::Dimension::D2 || history.dimension != current.dimension ||
            current.width != history.width || current.height != history.height ||
            current.width != std::max(si & 0x3FFF, s.tiled_width) || !current.height) return;
        gpu::Surface next{ci & 0xFFF, 0, 1u << std::min((si >> 16) & 3, 2u), si & 0x3FFF};
        if (copy_back_ && (!SameSurface(next, surface_) || current.width != width_ || current.height != height_)) {
            Failure("motion surface changed before copy-back"); return;
        }
        surface_ = next; width_ = current.width; height_ = current.height;
        current_ = current.base; history_ = history.base; motion_ = true; failed_history_ = false;
        if (trace_ && trace_count_ < 24) {
            const uint32_t bits = ReadBE(s.consts + (256 + 219) * 16);
            float weight; std::memcpy(&weight, &bits, 4);
            if (std::isfinite(weight) && std::abs(weight - last_weight_) > .025f) {
                const float adjusted = weight > .2f && weight <= .900001f ?
                    .2f + std::clamp((weight - .2f) / .7f, 0.f, 1.f) * (std::pow(.9f, exponent_) - .2f) : weight;
                LOGR("afterimage: native=%g effective=%g dt=%g exponent=%g current=%08X history=%08X FP32/key0",
                     weight, adjusted, elapsed_, exponent_, current_, history_);
                last_weight_ = weight; ++trace_count_;
            }
        }
    }
    void EndDraw() override { drawing_ = gps_draw_ = false; if (!seeded_) motion_ = false; }
    bool TargetKey(const gpu::Surface& sf, bool depth, uint64_t& key) override {
        if (Selected(sf, depth)) key = kHistoryTarget;
        else if (hdr_.Selected(sf, depth)) key = condemned2::HdrScene::kTarget;
        return true;
    }
    void MakeTarget(const gpu::Surface& sf, bool depth, uint32_t, uint32_t, float&, DXGI_FORMAT& fmt) override {
        if (Selected(sf, depth)) fmt = kHistoryFormat;
        else if (hdr_.Selected(sf, depth)) fmt = DXGI_FORMAT_R16G16B16A16_FLOAT;
    }
    void TargetSamples(const gpu::Surface& sf, bool depth, uint32_t& samples) override {
        if (Selected(sf, depth)) samples = 1; // Exact full-screen pass, no depth or second colour target.
    }
    bool TargetFailed(const gpu::Surface&, bool, uint64_t key) override {
        if (hdr_.Failed(key)) return true;
        if (key != kHistoryTarget) return false;
        Failure("target allocation"); motion_ = copy_back_ = seeded_ = false;
        return true;
    }
    bool Bound(gpu::Context& context, const gpu::State& state, gpu::Target* rt, gpu::Target* ds) override {
        const bool changed=BoundTargets(context,rt);
        return ao_.Bound(context,state,rt,ds) || changed;
    }
    bool BoundScene(gpu::SceneContext& context, const gpu::State& state, gpu::Target* rt, gpu::Target* ds) override {
        const bool changed=BoundTargets(context,rt);
        return ao_.BoundScene(context,state,rt,ds) || changed;
    }
    bool BoundTargets(gpu::SceneContext& context,gpu::Target* rt) {
        if (motion_) {
            if (!rt || rt->key != kHistoryTarget || rt->fmt != kHistoryFormat || rt->samples != 1 ||
                (!copy_back_ && !context.SeedTarget(*rt, hdr_.SourceKey()))) {
                Failure("target seed"); motion_ = seeded_ = false;
                return true;
            }
            seeded_ = copy_back_ = true;
            if (hdr_.Active()) context.Capture(*rt, "hdr_scene_before_motion", 1);
            return true; // Seed replaced root views; backend rebinds them and the target.
        }
        if (copy_back_ && rt && rt->key == hdr_.SourceKey() && SameSurface(rt->surface, surface_) && rt->width == width_) {
            if (!context.SeedTarget(*rt, kHistoryTarget)) Failure("normal target copy-back");
            copy_back_ = false;
            return true;
        }
        return hdr_.Bound(context, rt);
    }
    void Constants(float (*)[4], float* ext, const gpu::Target* rt, uint32_t) override {
        if (gps_draw_) { condemned2::FillGpsPromptConstants(ext); return; }
        ext[0] = seeded_ && rt && rt->key == kHistoryTarget ? 1.f : 0.f;
        ext[1] = exponent_;
        ext[2] = hdr_.Active() && rt && (rt->key == kHistoryTarget || rt->key == condemned2::HdrScene::kTarget) ? 1.f : 0.f;
    }
    void ResolveDestination(const gpu::Target& source, const gpu::ResolveArgs& args,
                            uint64_t& key, DXGI_FORMAT& format) override {
        hdr_.Resolve(source, args, key, format);
        if (source.key != kHistoryTarget) return;
        key = 0;
        if (!failed_history_ && args.source == 0 && args.dst_base == history_ && args.dst_faces == 1 &&
            args.dst_format == uint32_t(xenos::TexFormat::k_8_8_8_8) &&
            args.dst_pitch == width_ && args.dst_height == height_ && args.exp_bias == 0)
            format = kHistoryFormat;
    }
    bool ResolveByteAlpha(const gpu::Target& source, const gpu::ResolveArgs&) const override {
        return hdr_.Active() && source.key == condemned2::HdrScene::kTarget;
    }
    void ResolveFailed(const gpu::Target& source, gpu::ResolveArgs& fallback) override {
        if (hdr_.Active() && (source.key == condemned2::HdrScene::kTarget || source.key == kHistoryTarget)) {
            hdr_.Failed(condemned2::HdrScene::kTarget);
            if (source.key != kHistoryTarget) return;
        }
        Failure("history resolve"); failed_history_ = true;
        // Keep already-drawn precision SOURCE for both halves and current resolve.
        // Reallocation on the second half must not discard the previously copied first half.
        if (fallback.dst_base == history_ && fallback.dst_pitch == width_ && fallback.dst_height == height_ &&
            fallback.dst_faces == 1 && fallback.exp_bias == 0) {
            fallback.rect = {0, 0, int32_t(width_), int32_t(height_)};
            fallback.dst_x = fallback.dst_y = 0;
        }
    }
    void ResolvingScene(gpu::SceneContext& context, const gpu::State& state, gpu::Target& depth, gpu::Target* color, const gpu::ResolveArgs& args) override {
        ao_.ResolveScene(context,state,depth,color,args);
        hdr_.Capture(context,depth,args);
    }
    void Resolving(gpu::Context& context, const gpu::State& state, gpu::Target& target, const gpu::ResolveArgs& args) override {
        ao_.Resolve(context, state, target, args);
        hdr_.Capture(context, target, args);
    }
    void Presenting(gpu::Context& context) override {
        ao_.Present(context);
        PresentScene(context);
    }
    void PresentScene(gpu::SceneContext& context) override {
        hdr_.Present(context);
        const auto now = Clock::now();
        elapsed_ = previous_ == Clock::time_point{} ? 1.f / 60 : std::chrono::duration<float>(now - previous_).count();
        previous_ = now;
        exponent_ = std::isfinite(elapsed_) && elapsed_ > 0 ? std::min(1.f, elapsed_ * 60.f) : 1.f;
    }
    std::string PixelOutput(const uint32_t* code, size_t dwords) const override {
        // GPS owns all four extension constants for packed key bindings.
        if (condemned2::GpsPromptProgram(code, dwords)) return {};
        if (!MotionProgram(code, dwords)) return condemned2::HdrPixelOutput(code, dwords);
        static std::atomic<bool> reported{false};
        if (!reported.exchange(true)) LOGR("afterimage: matched native motion blend; floating history and continuous timing");
        return R"(
    // Only the separately seeded FP32 target enables this output path.
    if (g_ext.x == 1.0) {
        if (c[219].x > 0.2 && c[219].x <= 0.900001 && g_ext.y > 0.0 && g_ext.y < 1.0) {
            float c2_strength = saturate((c[219].x - 0.2) / 0.7);
            float c2_weight = lerp(0.2, pow(0.9, g_ext.y), c2_strength);
            // Native r1 is history minus processed current. Preserve all native blur taps.
            oC[0].rgb += (c2_weight - c[219].x) * r[1].xyz;
        }
        // The former UNORM target clamped RGB and stored byte-valued HDR alpha.
        oC[0].rgb = g_ext.z == 1.0 ? max(oC[0].rgb, 0.0) : saturate(oC[0].rgb);
        oC[0].a = round(saturate(oC[0].a) * 255.0) / 255.0;
    }
)";
    }
    bool TransformPixelSource(const uint32_t* code, size_t dwords, std::string& source) const override {
        return condemned2::TransformHdrPixelSource(code, dwords, source);
    }
};
}
void condemned2::InstallAfterimageShader(GpsPromptSnapshot (*snapshot_reader)(), int (*ao_quality_reader)()) {
    SetGpsPromptSnapshotReader(snapshot_reader);
    gpu::SetExtension(std::make_unique<Afterimage>(ao_quality_reader));
}
