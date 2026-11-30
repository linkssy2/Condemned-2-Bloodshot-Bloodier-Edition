#include <array>
#include <cassert>
#include <cstdio>

#include "xdk/hle.h"

// Exercise the production method without registering wrappers or starting audio.
#undef HLE_FUNC
#define HLE_FUNC(name) static uint64_t hle_##name(PPCContext& ctx, const ::kernel::Args& a)
#include "../sdk/runtime/xdk/xaudio.cpp"

namespace kernel { uint8_t* g_base = nullptr; }
namespace mem {
void FreeSystem(uint32_t) {}
bool IsCommitted(uint32_t p) { return p > 0 && p < 256; }
}
namespace audio {
struct XmaDecoder::Impl {};
unsigned probe_packets = 0, probe_flushes = 0;
XmaDecoder::XmaDecoder(uint32_t, uint32_t) : impl_(std::make_unique<Impl>()) {}
XmaDecoder::~XmaDecoder() = default;
void XmaDecoder::Packet(const uint8_t*, std::vector<float>& pcm) {
    ++probe_packets; pcm.insert(pcm.end(), {1.25f, -.25f});
}
void XmaDecoder::Flush(std::vector<float>& pcm) { ++probe_flushes; pcm.push_back(.125f); }
void XmaDecoder::Reset() {}
}
namespace logx { void Write(Level, const char*, ...) {} }

struct ReverbProbe final : audio::Reverb {
    unsigned native_calls = 0, i3dl2_calls = 0;
    audio::ReverbNative native{};
    audio::I3dl2 i3dl2{};
    uint32_t InChannels() const override { return 2; }
    uint32_t OutChannels() const override { return 6; }
    void Set(const audio::I3dl2& p) override { i3dl2 = p; i3dl2_calls++; }
    void SetNative(const audio::ReverbNative& p) override { native = p; native_calls++; }
    void Process(const float*, float*, uint32_t) override { assert(false); }
};

int main() {
    // A device lost long after startup must not make the mixer catch up a stale deadline at CPU speed.
    const auto old_deadline = std::chrono::steady_clock::time_point{};
    const auto lost_at = old_deadline + std::chrono::minutes(10);
    const auto silent_frame = std::chrono::microseconds(1000000ull * xaudio::kFrame / xaudio::kRate);
    assert(xaudio::NextSilentDeadline(old_deadline, lost_at) == lost_at + silent_frame);
    assert(xaudio::NextSilentDeadline(lost_at + silent_frame, lost_at) == lost_at + silent_frame * 2);
    std::puts("PASS: device-loss pacing advances one silent frame without stale-deadline catch-up");
    std::array<uint8_t, 256> memory;
    kernel::g_base = memory.data();
    // The last decoded samples must play before a whole-buffer XMA loop resets.
    // A queued continuation without a loop must keep the decoder's held samples.
    for (const uint32_t loops : {0u, 1u, xaudio::kLoopForever}) {
        for (bool queued : {false, true}) {
            xaudio::Voice looping;
            looping.type = xaudio::kTypeXma; looping.channels = 1;
            looping.xma = std::make_unique<audio::XmaDecoder>(44100, 1);
            looping.xma_budget = 1;
            looping.done_callback = 123; looping.done_context = 456;
            xaudio::Packet packet{};
            packet.buffer = 32; packet.bytes = xaudio::kXmaPacketBytes;
            packet.loops = loops; packet.context = 789;
            looping.packets.push_back(packet);
            if (queued) { packet.loops = 0; looping.packets.push_back(packet); }
            audio::probe_packets = audio::probe_flushes = 0;
            xaudio::g_done.clear();
            const bool drains = loops || !queued;
            assert(xaudio::XmaReady(looping, 2) == drains);
            assert(audio::probe_packets == 1 && audio::probe_flushes == unsigned(drains));
            assert(looping.pcm.size() == (drains ? 3u : 2u) && looping.pcm[0] == 1.25f);
            assert(looping.xma_flushed == drains);
            assert(!xaudio::XmaReady(looping, 3));
            assert(audio::probe_flushes == unsigned(drains)); // drain only once
            assert(xaudio::NextPacket(looping) == bool(loops || queued));
            assert(looping.pcm.empty() && !looping.xma_flushed && looping.xma_packet == 0);
            assert(xaudio::g_done.size() == (loops ? 0u : 1u));
            if (!loops) continue;
            assert(looping.packets.front().loops == (loops == xaudio::kLoopForever ? loops : 0));
            looping.xma_budget = 1;
            const bool drains_again = loops == xaudio::kLoopForever || !queued;
            assert(xaudio::XmaReady(looping, 2) == drains_again);
            assert(audio::probe_packets == 2 && audio::probe_flushes == unsigned(drains) + unsigned(drains_again));
            // Ending an infinite loop must finish the current buffer and then advance normally.
            looping.packets.front().loops = 0;
            assert(xaudio::NextPacket(looping) == queued);
            assert(xaudio::g_done.size() == 1 && xaudio::g_done[0].context == 456 &&
                   xaudio::g_done[0].packet == 789);
        }
    }
    xaudio::g_done.clear();
    std::puts("PASS: XMA loop tail drain, finite/infinite repeats, queued continuation, callback and float headroom");
    constexpr uint32_t handle = 0x1000;
    constexpr uint32_t out = 16;
    struct Case { bool source; uint8_t type; uint32_t channels; uint32_t rate; };
    for (const Case c : {Case{true, 1, 2, 22050}, Case{true, 4, 6, 44100},
                         Case{false, 0, 4, 0}, Case{false, 0, 6, 48000}}) {
        auto voice = std::make_unique<xaudio::Voice>();
        voice->handle = handle;
        voice->source = c.source;
        voice->type = c.type;
        voice->channels = c.channels;
        voice->rate = c.rate;
        xaudio::g_voices[handle] = std::move(voice);
        for (uint32_t object : {handle, handle + xaudio::kSourcePartAt}) {
            memory.fill(0xA5);
            PPCContext ctx{};
            ctx.r[3] = object;
            ctx.r[4] = out;
            xaudio::GetFormatMethod(ctx, nullptr);
            assert(uint32_t(ctx.r[3]) == 0);
            const std::array<uint8_t, 8> expected{0, uint8_t(c.channels), 0, 0, 0, 0, 0xBB, 0x80};
            assert(std::memcmp(memory.data() + out, expected.data(), expected.size()) == 0);
            assert(memory[out - 1] == 0xA5 && memory[out + 8] == 0xA5);
            const auto& kept = *xaudio::g_voices.at(handle);
            assert(kept.type == c.type && kept.rate == c.rate && kept.channels == c.channels);
        }
    }
    memory.fill(0xA5);
    PPCContext ctx{};
    ctx.r[3] = 0xDEAD;
    ctx.r[4] = out;
    xaudio::GetFormatMethod(ctx, nullptr);
    assert(uint32_t(ctx.r[3]) == 0x80070057);
    for (uint8_t byte : memory) assert(byte == 0xA5);

    // PCM positions are passed by pointer; the getter returns the aligned byte offset.
    constexpr uint32_t position = 32;
    for (const Case c : {Case{true, 1, 2, 48000}, Case{true, 2, 1, 22050}, Case{true, 0, 2, 48000}}) {
        auto& voice = *xaudio::g_voices.at(handle);
        voice.type = c.type;
        voice.channels = c.channels;
        voice.rate = c.rate;
        const uint32_t align = c.type == 1 ? c.channels * 2 : c.type == 0 ? c.channels * 4 : c.channels;
        for (uint32_t bytes : {0u, 260u, 263u}) {
            memory.fill(0xA5);
            kernel::W32(position, bytes);
            voice.frame = 99999;
            ctx.r[3] = handle + xaudio::kSourcePartAt;
            ctx.r[4] = position;
            assert(xaudio::hle_XAudioSourceVoice_SetPacketPosition(ctx, kernel::Args{ctx}) == 0);
            assert(voice.frame == bytes / align);
            assert(kernel::R32(position) == bytes);
            ctx.r[4] = out;
            assert(xaudio::hle_XAudioSourceVoice_GetPacketPosition(ctx, kernel::Args{ctx}) == 0);
            assert(kernel::R32(out) == bytes / align * align);
            assert(memory[out - 1] == 0xA5 && memory[out + 4] == 0xA5);
            assert(memory[position - 1] == 0xA5 && memory[position + 4] == 0xA5);
        }
    }
    ctx.r[3] = 0xDEAD;
    ctx.r[4] = 0xFFFFFFFF; // an invalid handle must not read the position pointer
    assert(xaudio::hle_XAudioSourceVoice_SetPacketPosition(ctx, kernel::Args{ctx}) == 0x80070057);

    // Equal-sized native and I3DL2 blocks must be selected by parameter ID.
    auto& voice = *xaudio::g_voices.at(handle);
    voice.reverb = std::make_unique<xaudio::Reverb>();
    auto probe = std::make_unique<ReverbProbe>();
    ReverbProbe* seen = probe.get();
    voice.reverb->host = std::move(probe);
    constexpr uint32_t descriptor = 64, params = 80;
    memory.fill(0);
    kernel::W32(descriptor, params);
    kernel::W32(descriptor + 4, 48);
    kernel::W32(params, 25);
    for (uint32_t i = 4; i < 16; i++) kernel::W8(params + i, uint8_t(i - 2));
    const float fields[]{5000, -6, -3, -4, -5, 1.5f, 0.75f, 27.432f};
    for (uint32_t i = 0; i < 8; i++) xaudio::PF(params + 16 + i * 4, fields[i]);
    ctx.r[3] = handle;
    ctx.r[4] = 0; // effect
    ctx.r[5] = 0; // native parameter
    ctx.r[6] = 3; // data
    ctx.r[7] = descriptor;
    assert(xaudio::hle_XAudioVoice_SetEffectParam(ctx, kernel::Args{ctx}) == 0);
    assert(seen->native_calls == 1 && seen->i3dl2_calls == 0);
    assert(seen->native.reflections_delay == 25 && seen->native.reverb_delay == 2);
    assert(seen->native.rear_delay == 3 && seen->native.position_left == 4);
    assert(seen->native.high_eq_cutoff == 13 && seen->native.room_filter_freq == 5000);
    assert(seen->native.room_filter_main == -6 && seen->native.decay_time == 1.5f);
    assert(seen->native.density == 0.75f && seen->native.room_size == 27.432f);
    kernel::W32(params, uint32_t(-1000));
    kernel::W32(params + 4, uint32_t(-100));
    xaudio::PF(params + 8, 0.5f);
    xaudio::PF(params + 12, 1.2f);
    xaudio::PF(params + 16, 0.8f);
    kernel::W32(params + 20, uint32_t(-200));
    xaudio::PF(params + 24, 0.01f);
    kernel::W32(params + 28, uint32_t(-300));
    xaudio::PF(params + 32, 0.02f);
    xaudio::PF(params + 36, 90);
    xaudio::PF(params + 40, 80);
    xaudio::PF(params + 44, 5000);
    ctx.r[5] = 1;
    assert(xaudio::hle_XAudioVoice_SetEffectParam(ctx, kernel::Args{ctx}) == 0);
    assert(seen->native_calls == 1 && seen->i3dl2_calls == 1);
    assert(seen->i3dl2.room == -1000 && seen->i3dl2.room_hf == -100);
    assert(seen->i3dl2.rolloff == 0.5f && seen->i3dl2.decay == 1.2f);
    assert(seen->i3dl2.hf_reference == 5000);
    xaudio::g_voices.clear();
    std::puts("PASS: GetFormat output float/48000 ABI, channels, guard bytes, input format preserved, invalid voice");
    std::puts("PASS: PCM16/PCM8/float seek pointer ABI, byte-position round trip, alignment and guards");
    std::puts("PASS: native parameter0 and I3DL2 parameter1 dispatch and guest endian conversion");
}
