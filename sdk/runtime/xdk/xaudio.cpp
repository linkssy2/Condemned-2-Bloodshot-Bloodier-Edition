// XAudio (the XDK's audio engine) entry points the title calls, implemented on a host mixer that plays through
// XAudio2. The library's own engine programs the audio hardware, so none of it runs: voices, packets, submixes and
// the reverb live here, a frame of 256 samples at 48 kHz at a time, as the console mixes. Effects a title registers
// are its own code and run as such.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "audio/xaudio2.h"
#include "audio/xma_decoder.h"
#include "audio_glitch_trace.h"
#include "audio_graph_trace.h"
#include "core/log.h"
#include "cpu/dispatch.h"
#include "kernel/memory.h"
#include "xdk/hle.h"
#include "xdk/layout.h"

// a title with no XAudio named leaves the engine out
#ifdef SUB_XAudioInitialize

using namespace kernel;

namespace xaudio {

namespace {

constexpr uint32_t kRate = audio::kOutputRate;
constexpr uint32_t kFrame = 256;        // samples per channel the engine mixes at a time
constexpr uint32_t kMasterChannels = 6;  // front left, front right, centre, LFE, back left, back right
constexpr uint32_t kMaxChannels = 8;
constexpr uint32_t kHandleBytes = 0x100;
constexpr uint32_t kSourcePartAt = 0x80;  // the source methods' object, inside the voice's block
constexpr uint32_t kVtableBytes = 0x80;
constexpr uint32_t kOk = 0;
constexpr uint32_t kFail = 0x80004005;        // E_FAIL
constexpr uint32_t kInvalidArg = 0x80070057;  // E_INVALIDARG
constexpr uint32_t kQueueMin = 3;              // host buffers of a frame kept queued, grown on a starve
constexpr uint32_t kQueueMax = 10;
constexpr uint32_t kXmaPacketBytes = audio::XmaDecoder::kPacketBytes;
constexpr uint32_t kXmaPacketsPerFrame = 16;  // a working stream needs one or two
constexpr uint8_t kReverbEffect = 3;  // the id of the library's reverb in its effect table

// a title's effect: registered as 12 bytes {u8 id out, GetSize, Create}, its object's vtable has Release at 4 and
// Process(this, buffer context, 0) at 0x18
constexpr uint32_t kRegisteredCreate = 0x08;
constexpr uint32_t kEffectRelease = 0x04;
constexpr uint32_t kEffectProcess = 0x18;
// the library's effect buffer: effects get the address 8 bytes in, samples are planar floats, 256 per channel
constexpr uint32_t kBufferContext = 0x08;
constexpr uint32_t kBufferRefs = 0x04;
constexpr uint32_t kBufferFormatChannels = 0x0D;
constexpr uint32_t kBufferFormatRate = 0x10;
constexpr uint32_t kBufferChannels = 0x15;
constexpr uint32_t kBufferRate = 0x18;
constexpr uint32_t kBufferSamples = 0x1C;
constexpr uint32_t kBufferHeader = 0x80;  // the samples follow, 128 byte aligned

// source voice init: type, then PCM channels and rate, or the XMA streams of 8 bytes {rate, u8 channels}
constexpr uint32_t kSourceType = 0x00;
constexpr uint32_t kPcmChannels = 0x04;
constexpr uint32_t kPcmRate = 0x08;
constexpr uint32_t kXmaStreams = 0x04;
constexpr uint32_t kXmaStream = 0x08;
constexpr uint32_t kXmaStreamBytes = 8;
constexpr uint32_t kXmaStreamChannels = 0x04;
constexpr uint32_t kSourceEffects = 0x44;
// packet done callback fn({context, packet context, status}) and its context
constexpr uint32_t kSourceDoneCallback = XDK_XAudio_SourceDoneCallback;
constexpr uint32_t kSourceDoneContext = XDK_XAudio_SourceDoneContext;
constexpr uint32_t kDoneInfoBytes = 12;
constexpr uint32_t kAborted = 0x80004004;  // E_ABORT, a flushed packet's status
// 16 bit PCM is 1 in every build, the other numbers move between builds
constexpr uint32_t kTypePcm = 1;
constexpr uint32_t kTypePcm8 = XDK_XAudio_SourcePcm8;
constexpr uint32_t kTypeFloat = XDK_XAudio_SourceFloat;
constexpr uint32_t kTypeXma = XDK_XAudio_SourceXma;
// submix voice init: its input format {u8 type, u8 channels, u32 rate}, then the channels its effects put out
constexpr uint32_t kSubmixChannels = 0x01;
constexpr uint32_t kSubmixRate = 0x04;
constexpr uint32_t kSubmixEffectChannels = 0x09;  // 6 when zero
constexpr uint32_t kSubmixEffects = 0x0C;
constexpr uint32_t kSubmixOutput = 0x10;
// packet: buffer, bytes, loop count, loop start and length in bytes (0 to the end)
constexpr uint32_t kPacketBuffer = 0x00;
constexpr uint32_t kPacketBytes = 0x04;
constexpr uint32_t kPacketLoops = 0x08;
constexpr uint32_t kPacketLoopStart = 0x0C;
constexpr uint32_t kPacketLoopLength = 0x10;
constexpr uint32_t kPacketContext = XDK_XAudio_PacketContext;
// the source part's 8 word packet: loop start and end in frames
constexpr uint32_t kBufferLoopEnd = 0x10;
constexpr uint32_t kBufferPacketContext = 0x1C;
constexpr uint32_t kLoopForever = 0xFFFFFFFF;
constexpr uint32_t kMaxLoops = 0xFF;
// GetVoiceState: started, and running with packets
constexpr uint8_t kStatePlaying = 0x01;
constexpr uint8_t kStateStarted = 0x40;
constexpr uint32_t kStartDeferred = 0x1;  // Start waits for XAudioStartDeferredVoices

struct Voice;

struct BlockGain {
    float from, target;
    bool interpolate;
    float At(uint32_t sample) const {
        if (!interpolate || sample + 1 == kFrame) return target;
        return std::lerp(from, target, float(sample + 1) / kFrame);
    }
};

struct GainRamp {
    float rendered = 1;
    bool initialized = false;
    BlockGain Begin(float target) {
        // First use is immediate; only changes to a previously rendered gain ramp.
        const BlockGain block{rendered, target, initialized && rendered != target &&
            std::isfinite(rendered) && std::isfinite(target)};
        rendered = target;
        initialized = true;
        return block;
    }
};

struct MapEntry {
    uint8_t in;
    uint8_t out;
    float volume;
    GainRamp gain;
};

struct Output {
    Voice* dest = nullptr;  // null: the master
    std::vector<MapEntry> map;
};

struct Packet {
    uint32_t buffer = 0;
    uint32_t bytes = 0;
    uint32_t loops = 0;
    uint32_t loop_start = 0;  // frames
    uint32_t loop_end = 0;
    uint32_t context = 0;
};

// the library's reverb, run as the host's
struct Reverb {
    std::unique_ptr<audio::Reverb> host;
    uint32_t index = 0;  // in the voice's effect chain
    bool enabled = true;
    std::vector<float> in;
    std::vector<float> out;
};

// a title's own effect, made by its Create and run by its Process on the mixer thread
struct GuestEffect {
    uint32_t object = 0;  // zero once released
    uint32_t buffer = 0;
    uint32_t index = 0;
    std::atomic<bool> enabled = true;
    ~GuestEffect() {
        if (buffer) mem::FreeSystem(buffer);
    }
};

struct Voice {
    uint32_t handle = 0;
    uint32_t refs = 1;
    bool source = false;
    uint8_t type = 0;
    uint32_t channels = 1;
    uint32_t rate = kRate;
    float volume = 1;
    GainRamp gain;
    float pitch = 0;  // octaves
    std::vector<Output> outputs;
    std::vector<float> mix;  // a submix's input this frame
    uint32_t effect_channels = kMasterChannels;
    std::unique_ptr<Reverb> reverb;
    std::shared_ptr<GuestEffect> effect;  // sources only
    // source
    std::deque<Packet> packets;
    double frame = 0;   // in the current packet, or in the XMA samples decoded
    double played = 0;  // source frames since the voice was made
    bool started = false;
    bool pending = false;  // a deferred Start
    bool ending = false;   // Discontinuity: stops once its packets are played
    uint32_t done_callback = 0;
    uint32_t done_context = 0;
    std::unique_ptr<audio::XmaDecoder> xma;
    std::vector<float> pcm;  // XMA decoded, interleaved; retain headroom before voice gain
    uint32_t xma_packet = 0;   // next XMA packet in the current buffer
    uint32_t xma_budget = 0;   // XMA packets it may still decode this frame
    bool xma_flushed = false;
    uint8_t traced_xma_packets = 0;
    AudioSignalHistory trace_input, trace_output;
    uint32_t trace_starts=0,trace_ends=0,trace_loops=0,trace_flushes=0;
    std::array<AudioGraphParam,7> trace_params{};
    uint32_t trace_param_mask=0;
};

struct Callback {
    uint32_t fn;
    uint32_t context;
};

struct Done {
    uint32_t fn;
    uint32_t context;
    uint32_t packet;
    uint32_t status;
};

std::recursive_mutex g_lock;
std::unordered_map<uint32_t, std::unique_ptr<Voice>> g_voices;  // by the handle the title holds
std::vector<Voice*> g_order;                                     // creation order
std::vector<Voice*> g_submix_order;
bool g_submix_order_dirty = true;
Voice* g_master = nullptr;                                       // made when a title first asks for it
std::unordered_map<uint32_t, Callback> g_callbacks;
std::vector<Done> g_done;  // packets the mixer finished, their callbacks run outside g_lock
uint32_t g_next_callback = 1;
uint32_t g_engine_refs = 0;
uint32_t g_next_effect = 0x80;
std::unordered_map<uint8_t, uint32_t> g_effect_create;  // registered id to its Create
std::mutex g_effect_lock;  // held while effect code runs, never together with g_lock
std::once_flag g_started;
std::atomic<bool> g_glitch_active{false};
AudioGainUpdates g_glitch_gains; // g_lock
std::atomic<bool> g_graph_active{AudioGraphTrace::Enabled()};
AudioSignalHistory g_graph_master_input,g_graph_master_output; // g_lock
std::array<AudioGraphParam,64> g_graph_params; // g_lock
uint32_t g_graph_param_count=0,g_graph_param_total=0; // g_lock

AudioGraphVoice GraphVoice(const Voice& v) {
    AudioGraphVoice r;r.handle=v.handle;r.type=v.type;r.channels=v.channels;r.rate=v.rate;r.gain=v.volume;
    r.decoder=reinterpret_cast<uintptr_t>(v.xma.get());r.frame=v.frame;r.queued=uint32_t(v.packets.size());
    r.starts=v.trace_starts;r.ends=v.trace_ends;r.loops=v.trace_loops;r.flushes=v.trace_flushes;
    r.params=v.trace_params;r.param_mask=v.trace_param_mask;
    r.effect=(v.effect&&v.effect->enabled&&v.effect->object)||(v.reverb&&v.reverb->enabled);
    if(!v.packets.empty()) {
        const auto& p=v.packets.front();r.packet=p.buffer;r.bytes=p.bytes;r.context=p.context;
        const uint32_t count=std::min(p.bytes,64u);
        if(p.buffer&&count&&p.buffer<=UINT32_MAX-count&&mem::IsCommitted(p.buffer)&&mem::IsCommitted(p.buffer+count-1)) {
            r.packet_host=reinterpret_cast<uintptr_t>(HostPtr(p.buffer));r.hash=14695981039346656037ull;r.hash_bytes=count;
            for(uint32_t i=0;i<count;++i){r.hash^=R8(p.buffer+i);r.hash*=1099511628211ull;}
        }
    }
    return r;
}
void GraphRoutes(const Voice& v,AudioGraphVoice& r) {
    for(const auto& output:v.outputs)for(const auto& map:output.map) {
        ++r.route_total;
        if(r.route_count<r.routes.size())r.routes[r.route_count++]={output.dest?output.dest->handle:0,map.in,map.out,
            map.gain.initialized?map.gain.rendered:map.volume,map.volume};
    }
}

enum class TraceEvent { Source, Submix, Master, Submit, Start, Stop, Volume, Pitch, Output, OutputVolume, Done, Mix, Xma, Nonfinite };

// Opt-in metadata only: bounded separately so packet traffic cannot hide later voice state.
template <TraceEvent event>
bool TraceAudio(uint32_t limit = 128, uint32_t period = 1) {
    static const bool enabled = diag::Requested("XEX_TRACE_AUDIO");
    static std::atomic<uint32_t> count{0};
    if (!enabled || count.load(std::memory_order_relaxed) >= limit * period) return false;
    uint32_t n = count.fetch_add(1, std::memory_order_relaxed);
    return n < limit * period && n % period == 0;
}

void TraceRouting(const Voice& v) {
    uint32_t maps = 0;
    uint32_t active = 0;
    float gain = 0;
    for (const Output& o : v.outputs) {
        uint32_t channels = o.dest ? o.dest->channels : kMasterChannels;
        for (const MapEntry& m : o.map) {
            maps++;
            if (m.in < v.channels && m.out < channels && m.volume != 0) active++;
            gain += std::abs(m.volume);
        }
    }
    LOGR("xaudio trace: routing voice=%08X outputs=%zu maps=%u active=%u absolute_gain=%g", v.handle,
         v.outputs.size(), maps, active, gain);
}

// the voice itself, or its source methods' object
Voice* Find(uint32_t handle) {
    auto it = g_voices.find(handle);
    if (it == g_voices.end()) it = g_voices.find(handle - kSourcePartAt);
    return it != g_voices.end() ? it->second.get() : nullptr;
}

uint32_t Virtual(uint32_t address) {
    return address && address < mem::kPhysicalSize ? mem::VirtualFromPhysical(address) : address;
}

// Graph

std::vector<MapEntry> ReadMap(uint32_t map) {
    std::vector<MapEntry> v;
    if (!map) return v;
    uint32_t n = R8(map);
    uint32_t e = R32(map + 4);
    for (uint32_t i = 0; i < n && e; i++) v.push_back({R8(e + i * 8), R8(e + i * 8 + 1), GF(e + i * 8 + 4)});
    return v;
}

// {u8 count, entries of {voice, channel map}}
std::vector<Output> ReadOutputs(uint32_t output) {
    std::vector<Output> v;
    if (!output) return v;
    uint32_t n = R8(output);
    uint32_t e = R32(output + 4);
    for (uint32_t i = 0; i < n && e; i++) {
        uint32_t dest = R32(e + i * 8);
        Voice* to = dest ? Find(dest) : nullptr;
        if (dest && !to) continue;
        v.push_back({to == g_master ? nullptr : to, ReadMap(R32(e + i * 8 + 4))});
    }
    return v;
}

// the console's default: channel to channel, mono to both fronts
std::vector<Output> DefaultOutputs(uint32_t channels) {
    Output o;
    if (channels == 1) o.map = {{0, 0, 1.0f}, {0, 1, 1.0f}};
    for (uint32_t c = 0; channels > 1 && c < channels && c < kMasterChannels; c++)
        o.map.push_back({uint8_t(c), uint8_t(c), 1.0f});
    return {o};
}

void ReplaceOutputs(Voice& voice, std::vector<Output> outputs) {
    if (!voice.source && (outputs.size() != voice.outputs.size() ||
        !std::equal(outputs.begin(), outputs.end(), voice.outputs.begin(),
                    [](const Output& a, const Output& b) { return a.dest == b.dest; })))
        g_submix_order_dirty = true;
    // Reassigning the same route must not reset its last rendered gain.
    for (size_t o = 0; o < std::min(outputs.size(), voice.outputs.size()); ++o) {
        if (outputs[o].dest != voice.outputs[o].dest) continue;
        auto& next = outputs[o].map;
        const auto& old = voice.outputs[o].map;
        for (size_t m = 0; m < std::min(next.size(), old.size()); ++m)
            if (next[m].in == old[m].in && next[m].out == old[m].out) next[m].gain = old[m].gain;
    }
    voice.outputs = std::move(outputs);
}

// A downstream bus must consume every upstream bus before it is sent to master.
// Rebuild only when routing changes, not on per-frame channel/gain updates.
void UpdateSubmixOrder() {
    if (!g_submix_order_dirty) return;
    g_submix_order_dirty = false;
    g_submix_order.clear();
    std::unordered_map<Voice*, size_t> incoming;
    for (Voice* v : g_order) if (!v->source) incoming.emplace(v, 0);
    for (Voice* v : g_order) if (!v->source)
        for (const auto& output : v->outputs)
            if (auto it = incoming.find(output.dest); it != incoming.end()) ++it->second;
    for (Voice* v : g_order) if (!v->source && incoming[v] == 0) g_submix_order.push_back(v);
    for (size_t i = 0; i < g_submix_order.size(); ++i)
        for (const auto& output : g_submix_order[i]->outputs)
            if (auto it = incoming.find(output.dest); it != incoming.end() && --it->second == 0)
                g_submix_order.push_back(output.dest);
    // Invalid cyclic graphs retain bounded, once-per-block processing.
    for (Voice* v : g_order) if (!v->source && incoming[v] != 0) g_submix_order.push_back(v);
}

std::unique_ptr<Reverb> MakeReverb(uint32_t in, uint32_t out) {
    auto r = std::make_unique<Reverb>();
    r->host = audio::MakeReverb(in, out, kFrame);
    if (!r->host) return nullptr;
    r->in.resize(size_t(kFrame) * r->host->InChannels());
    r->out.resize(size_t(kFrame) * r->host->OutChannels());
    return r;
}

void PF(uint32_t va, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    W32(va, v);
}

// the allocator object Create takes: alloc(this, size) at 0x14, the other slots do nothing
void AllocatorAlloc(PPCContext& ctx, uint8_t*) { ctx.r[3] = mem::AllocSystem(uint32_t(ctx.r[4]), 128); }
void AllocatorNothing(PPCContext& ctx, uint8_t*) { ctx.r[3] = 0; }

uint32_t Allocator() {
    constexpr uint32_t kSlots = 8;
    constexpr uint32_t kAllocSlot = 0x14 / 4;
    static const uint32_t object = [] {
        uint32_t o = mem::AllocSystem(4 + kSlots * 4);
        W32(o, o + 4);
        for (uint32_t i = 0; i < kSlots; i++)
            W32(o + 4 + i * 4, dispatch::HostThunk(i == kAllocSlot ? AllocatorAlloc : AllocatorNothing));
        return o;
    }();
    return object;
}

uint32_t NewEffectBuffer(uint32_t channels) {
    uint32_t b = mem::AllocSystem(kBufferHeader + kMaxChannels * kFrame * 4, 128);
    std::memset(HostPtr(b), 0, kBufferHeader);
    W32(b + kBufferRefs, 1);
    W8(b + kBufferFormatChannels, uint8_t(channels));
    W32(b + kBufferFormatRate, kRate);
    W8(b + kBufferChannels, uint8_t(channels));
    W32(b + kBufferRate, kRate);
    W32(b + kBufferSamples, b + kBufferHeader);
    return b;
}

std::shared_ptr<GuestEffect> MakeGuestEffect(PPCContext& ctx, uint32_t create, uint32_t init, uint32_t channels) {
    uint32_t out = mem::AllocSystem(4);
    W32(out, 0);
    uint32_t hr = uint32_t(CallGuest(ctx, create, {init, Allocator(), out}));
    uint32_t object = R32(out);
    mem::FreeSystem(out);
    if (hr || !object) {
        LOGR("xaudio: effect %u failed to create (%08X), the voice plays dry", R8(init), hr);
        return nullptr;
    }
    auto e = std::make_shared<GuestEffect>();
    e->object = object;
    e->buffer = NewEffectBuffer(channels);
    return e;
}

uint32_t RegisteredCreate(uint8_t id) {
    std::lock_guard lock(g_lock);
    auto it = g_effect_create.find(id);
    return it != g_effect_create.end() ? it->second : 0;
}

// {u8 count, entries of pointers to {u8 effect id, init}}: the library's reverb runs as the host's, a title's own
// effect as its guest code; called without g_lock
void ReadEffects(PPCContext& ctx, Voice& v, uint32_t chain) {
    if (!chain) return;
    uint32_t n = R8(chain);
    uint32_t e = R32(chain + 4);
    for (uint32_t i = 0; i < n && e; i++) {
        uint32_t init = R32(e + i * 4);
        uint8_t id = R8(init);
        uint32_t create = RegisteredCreate(id);
        if (id == kReverbEffect && !v.reverb) {
            v.reverb = MakeReverb(v.channels, v.effect_channels);
            if (v.reverb) v.reverb->index = i;
        } else if (create && v.source && !v.effect) {
            v.effect = MakeGuestEffect(ctx, create, init, v.channels);
            if (v.effect) v.effect->index = i;
        } else {
            LOGR("xaudio: effect %u not run, the voice plays dry", id);
        }
    }
}

// a frame through the effect, in place; with g_effect_lock held
void RunEffect(PPCContext& ctx, GuestEffect& e, std::vector<float>& samples, uint32_t channels) {
    uint32_t planar = e.buffer + kBufferHeader;
    for (uint32_t c = 0; c < channels; c++)
        for (uint32_t s = 0; s < kFrame; s++) PF(planar + (c * kFrame + s) * 4, samples[s * channels + c]);
    uint32_t process = R32(R32(e.object) + kEffectProcess);
    CallGuest(ctx, process, {e.object, e.buffer + kBufferContext, 0});
    for (uint32_t c = 0; c < channels; c++)
        for (uint32_t s = 0; s < kFrame; s++) samples[s * channels + c] = GF(planar + (c * kFrame + s) * 4);
}

void ReleaseEffect(PPCContext& ctx, GuestEffect& e) {
    std::lock_guard lock(g_effect_lock);
    CallGuest(ctx, R32(R32(e.object) + kEffectRelease), {e.object});
    e.object = 0;
}

// the library's reverb parameters: I3DL2, 12 words
void SetReverb(Reverb& r, uint32_t p) {
    auto i32 = [](uint32_t va) { return int32_t(R32(va)); };
    r.host->Set({i32(p), i32(p + 4), GF(p + 8), GF(p + 12), GF(p + 16), i32(p + 20), GF(p + 24), i32(p + 28),
                 GF(p + 32), GF(p + 36), GF(p + 40), GF(p + 44)});
}

// Native parameter 0: a delay word, twelve byte controls, then eight floats.
// Parameter 1 is the equally sized I3DL2 block above; their layouts are distinct.
void SetNativeReverb(Reverb& r, uint32_t p) {
    r.host->SetNative({R32(p), R8(p + 4), R8(p + 5), R8(p + 6), R8(p + 7), R8(p + 8), R8(p + 9),
                      R8(p + 10), R8(p + 11), R8(p + 12), R8(p + 13), R8(p + 14), R8(p + 15),
                      GF(p + 16), GF(p + 20), GF(p + 24), GF(p + 28), GF(p + 32), GF(p + 36),
                      GF(p + 40), GF(p + 44)});
}

// Sources

uint32_t BlockAlign(const Voice& v) {
    if (v.type == kTypePcm8) return v.channels;
    if (v.type == kTypeFloat) return v.channels * 4;
    return v.channels * 2;
}

void DropPackets(Voice& v, uint32_t status, std::vector<Done>& done) {
    if (v.done_callback)
        for (const Packet& p : v.packets) done.push_back({v.done_callback, v.done_context, p.context, status});
    v.packets.clear();
}

// the voice's current packet starts over, or the next one; false once the queue is empty
bool NextPacket(Voice& v) {
    Packet& p = v.packets.front();
    if(g_graph_active.load(std::memory_order_relaxed)){++v.trace_ends;if(p.loops)++v.trace_loops;}
    if (p.loops) {
        if (p.loops != kLoopForever) p.loops--;
        v.frame = v.type == kTypeXma ? 0 : p.loop_start;
    } else {
        if (v.done_callback) g_done.push_back({v.done_callback, v.done_context, p.context, kOk});
        v.packets.pop_front();
        v.frame = 0;
    }
    v.xma_packet = 0;
    v.xma_flushed = false;
    v.pcm.clear();
    return !v.packets.empty();
}

// a frame of the source at position f, channel c, from PCM in guest memory or decoded XMA
float SourceSample(Voice& v, uint32_t f, uint32_t c) {
    if (v.type == kTypeXma) return v.pcm[size_t(f) * v.channels + c];
    const Packet& p = v.packets.front();
    if (v.type == kTypePcm8) return (int(R8(p.buffer + f * BlockAlign(v) + c)) - 128) / 128.0f;
    if (v.type == kTypeFloat) return GF(p.buffer + f * BlockAlign(v) + c * 4);
    return int16_t(R16(p.buffer + f * BlockAlign(v) + c * 2)) / 32768.0f;
}

// decoded XMA up to frame f of the current buffer; false past its end
bool XmaReady(Voice& v, uint32_t f) {
    const Packet& p = v.packets.front();
    uint32_t packets = p.bytes / kXmaPacketBytes;
    while (v.pcm.size() / v.channels <= f) {
        if (v.xma_packet < packets) {
            if (!v.xma_budget) return false;
            v.xma_budget--;
            size_t before = v.pcm.size() / v.channels;
            v.xma->Packet(static_cast<const uint8_t*>(HostPtr(p.buffer + v.xma_packet++ * kXmaPacketBytes)), v.pcm);
            if (v.traced_xma_packets < 2 && TraceAudio<TraceEvent::Xma>()) {
                v.traced_xma_packets++;
                LOGR("xaudio trace: XMA voice=%08X packet=%u/%u channels=%u rate=%u frames_before=%zu frames_after=%zu",
                     v.handle, v.xma_packet, packets, v.channels, v.rate, before, v.pcm.size() / v.channels);
            }
            continue;
        }
        // A whole-buffer loop must play its delayed tail and reset before replaying its first packet.
        if (v.xma_flushed || (v.packets.size() > 1 && !p.loops)) return false;
        v.xma->Flush(v.pcm);
        v.xma_flushed = true;
    }
    return true;
}

// the frames the current packet plays to
uint32_t PacketEnd(Voice& v) {
    const Packet& p = v.packets.front();
    if (v.type == kTypeXma) return ~0u;
    uint32_t end = p.bytes / BlockAlign(v);
    return p.loops && p.loop_end ? std::min(p.loop_end, end) : end;
}

bool FrameReady(Voice& v, uint32_t f) { return v.type == kTypeXma ? XmaReady(v, f) : f < PacketEnd(v); }

// decoding stops for the frame and picks up on the next, so the engine never waits on it
void ReportXmaStall(const Voice& v) {
    static bool logged = false;
    if (std::exchange(logged, true)) return;
    LOGR("xaudio: XMA voice at %u Hz, %u channels, pitch %.2f decodes %u packets a frame without enough samples", v.rate,
         v.channels, v.pitch, kXmaPacketsPerFrame);
}

// one output frame of the voice into out (channels interleaved), resampled by its rate and pitch
void RenderSource(Voice& v, float* out, float* raw = nullptr) {
    const auto gain = v.gain.Begin(v.volume);
    bool nonzero = false;
    double step = double(v.rate) / kRate * std::exp2(v.pitch);
    constexpr uint32_t kMaxTurns = 64;  // packets or loops that play nothing
    uint32_t s = 0;
    uint32_t turns = 0;
    v.xma_budget = kXmaPacketsPerFrame;
    while (s < kFrame && !v.packets.empty()) {
        uint32_t f = uint32_t(v.frame);
        if (!FrameReady(v, f)) {
            if (v.type == kTypeXma && !v.xma_budget) {
                ReportXmaStall(v);
                break;
            }
            if (++turns > kMaxTurns) {
                DropPackets(v, kOk, g_done);
                break;
            }
            NextPacket(v);
            continue;
        }
        uint32_t g = FrameReady(v, f + 1) ? f + 1 : f;
        double t = v.frame - f;
        const float volume = gain.At(s);
        for (uint32_t c = 0; c < v.channels; c++) {
            float a = SourceSample(v, f, c);
            const float sample = float(a + (SourceSample(v, g, c) - a) * t);
            nonzero |= sample != 0;
            out[s * v.channels + c] = sample * volume;
            if(raw)raw[s * v.channels + c]=sample;
        }
        v.frame += step;
        v.played += step;
        s++;
    }
    if (!nonzero) v.gain.initialized = false;
}

// Mixing

float* Destination(Voice* dest, std::vector<float>& master, uint32_t& channels) {
    if (!dest) {
        channels = kMasterChannels;
        return master.data();
    }
    channels = dest->channels;
    return dest->mix.data();
}

// in holds the voice's frame at in_channels; map entries past the destination's channels are dropped
void Route(Voice& v, const float* in, uint32_t in_channels, std::vector<float>& master) {
    for (Output& o : v.outputs) {
        uint32_t channels = 0;
        float* dst = Destination(o.dest, master, channels);
        for (MapEntry& m : o.map) {
            if (m.in >= in_channels || m.out >= channels) continue;
            const auto gain = m.gain.Begin(m.volume);
            bool nonzero = false;
            for (uint32_t s = 0; s < kFrame; s++) {
                const float sample = in[s * in_channels + m.in];
                nonzero |= sample != 0;
                dst[s * channels + m.out] += sample * gain.At(s);
            }
            // Silence has no audible gain to preserve. In particular, a new
            // submix's silent unity defaults must not leak into a quiet onset.
            if (!nonzero) m.gain.initialized = false;
        }
    }
}

void ApplyVolume(Voice& v, float* samples, uint32_t channels) {
    const auto gain = v.gain.Begin(v.volume);
    bool nonzero = false;
    for (uint32_t s = 0; s < kFrame; ++s) {
        const float volume = gain.At(s);
        for (uint32_t c = 0; c < channels; ++c) {
            nonzero |= samples[s * channels + c] != 0;
            samples[s * channels + c] *= volume;
        }
    }
    if (!nonzero) v.gain.initialized = false;
}

// buf comes back holding the reverb's output, the channel count returned
uint32_t RunReverb(Voice& v, std::vector<float>& buf) {
    Reverb& r = *v.reverb;
    uint32_t in = r.host->InChannels();
    uint32_t out = r.host->OutChannels();
    for (uint32_t s = 0; s < kFrame; s++) {
        for (uint32_t c = 0; c < in; c++) {
            float sum = 0;
            for (uint32_t k = c; k < v.channels; k += in) sum += buf[s * v.channels + k];
            r.in[s * in + c] = sum;
        }
    }
    r.host->Process(r.in.data(), r.out.data(), kFrame);
    buf = r.out;
    return out;
}

// a source voice's frame, rendered under g_lock and run through its effect outside it
struct Rendered {
    uint32_t handle;
    uint32_t channels;
    std::shared_ptr<GuestEffect> effect;
    std::vector<float> samples;
    AudioGraphVoice trace;
};

// a frame of the whole graph into the 5.1 master; effect code runs without g_lock, as it may wait on title locks whose
// holders call the engine
void MixFrame(PPCContext& ctx, float* out, AudioGainUpdates* gain_updates = nullptr,AudioGraphBlock* graph = nullptr) {
    std::vector<Rendered> sources;
    {
        std::lock_guard lock(g_lock);
        for (Voice* v : g_order) {
            if (v->ending && v->packets.empty()) {
                v->started = false;
                v->ending = false;
            }
            if (!v->source || !v->started || v->packets.empty()) continue;
            Rendered r{v->handle, v->channels, v->effect, std::vector<float>(size_t(kFrame) * v->channels, 0.0f)};
            std::array<float,kFrame*kMaxChannels> raw;
            if(graph){raw.fill(0);r.trace=GraphVoice(*v);}
            RenderSource(*v, r.samples.data(),graph?raw.data():nullptr);
            if(graph) {
                r.trace.input=v->trace_input.Read(raw.data(),kFrame,v->channels,graph->index);
                r.trace.frame_end=v->frame;r.trace.packet_end=v->packets.empty()?0:v->packets.front().buffer;
                r.trace.ends=v->trace_ends;r.trace.loops=v->trace_loops;
            }
            sources.push_back(std::move(r));
        }
    }
    {
        std::lock_guard lock(g_effect_lock);
        for (Rendered& r : sources)
            if (r.effect && r.effect->enabled && r.effect->object) RunEffect(ctx, *r.effect, r.samples, r.channels);
    }
    std::lock_guard lock(g_lock);
    const bool trace_mix = TraceAudio<TraceEvent::Mix>(600, kRate / kFrame);
    std::vector<float> master(size_t(kFrame) * kMasterChannels, 0.0f);
    std::vector<float> buf;
    for (Voice* v : g_order)
        if (!v->source) std::fill(v->mix.begin(), v->mix.end(), 0.0f);
    for (const Rendered& r : sources)
        if (Voice* v = Find(r.handle)) {
            if(graph) {
                auto sample=r.trace;sample.output=v->trace_output.Read(r.samples.data(),kFrame,r.channels,graph->index);
                GraphRoutes(*v,sample);graph->Source(sample);
            }
            Route(*v, r.samples.data(), r.channels, master);
        }
    UpdateSubmixOrder();
    for (Voice* v : g_submix_order) {
        buf = v->mix;
        AudioGraphVoice sample;
        if(graph){sample=GraphVoice(*v);sample.input=v->trace_input.Read(buf.data(),kFrame,v->channels,graph->index);}
        uint32_t channels = v->channels;
        if (v->reverb && v->reverb->enabled) channels = RunReverb(*v, buf);
        ApplyVolume(*v, buf.data(), channels);
        if(graph){sample.output=v->trace_output.Read(buf.data(),kFrame,channels,graph->index);GraphRoutes(*v,sample);graph->Submix(sample);}
        if (trace_mix) {
            size_t nonfinite = std::count_if(buf.begin(), buf.end(), [](float x) { return !std::isfinite(x); });
            if (nonfinite && TraceAudio<TraceEvent::Nonfinite>(16)) {
                size_t input = std::count_if(v->mix.begin(), v->mix.end(), [](float x) { return !std::isfinite(x); });
                LOGR("xaudio trace: nonfinite submix=%08X reverb=%u channels=%u volume=%g input=%zu output=%zu",
                     v->handle, unsigned(v->reverb && v->reverb->enabled), channels, v->volume, input, nonfinite);
            }
        }
        Route(*v, buf.data(), channels, master);
    }
    if(graph)graph->master_input=g_graph_master_input.Read(master.data(),kFrame,kMasterChannels,graph->index);
    if (g_master)
        ApplyVolume(*g_master, master.data(), kMasterChannels);
    if(graph) {
        graph->master_output=g_graph_master_output.Read(master.data(),kFrame,kMasterChannels,graph->index);
        graph->param_count=g_graph_param_count;
        std::copy_n(g_graph_params.begin(),g_graph_param_count,graph->params.begin());g_graph_param_count=0;
    }
    if (trace_mix) {
        uint32_t started = 0;
        size_t queued = 0;
        for (const Voice* v : g_order) {
            if (v->source && v->started) started++;
            queued += v->packets.size();
        }
        size_t source_nonzero = 0;
        size_t xma_nonzero = 0;
        size_t source_nonfinite = 0;
        uint32_t xma_rendered = 0;
        for (const Rendered& r : sources) {
            size_t nonzero = std::count_if(r.samples.begin(), r.samples.end(), [](float x) { return x != 0; });
            source_nonzero += nonzero;
            source_nonfinite += std::count_if(r.samples.begin(), r.samples.end(), [](float x) { return !std::isfinite(x); });
            Voice* v = Find(r.handle);
            if (v && v->type == kTypeXma) {
                xma_rendered++;
                xma_nonzero += nonzero;
            }
        }
        size_t master_nonzero = std::count_if(master.begin(), master.end(), [](float x) { return x != 0; });
        size_t master_nonfinite = 0;
        float peak[kMasterChannels]{};
        for (size_t i = 0; i < master.size(); i++) {
            if (!std::isfinite(master[i])) master_nonfinite++;
            else peak[i % kMasterChannels] = std::max(peak[i % kMasterChannels], std::abs(master[i]));
        }
        LOGR("xaudio trace: mix voices=%zu started=%u rendered=%zu queued=%zu source_nonzero=%zu master_nonzero=%zu xma_rendered=%u xma_nonzero=%zu source_nonfinite=%zu master_nonfinite=%zu peak=%g,%g,%g,%g,%g,%g",
             g_order.size(), started, sources.size(), queued, source_nonzero, master_nonzero, xma_rendered, xma_nonzero,
             source_nonfinite, master_nonfinite, peak[0], peak[1], peak[2], peak[3], peak[4], peak[5]);
    }
    std::copy(master.begin(), master.end(), out);
    if (gain_updates) { *gain_updates = g_glitch_gains; g_glitch_gains = {}; }
}

void RunDone(PPCContext& ctx, const std::vector<Done>& done) {
    if (done.empty()) return;
    if (TraceAudio<TraceEvent::Done>()) LOGR("xaudio trace: done callbacks=%zu", done.size());
    uint32_t info = mem::AllocSystem(kDoneInfoBytes);
    for (const Done& d : done) {
        W32(info, d.context);
        W32(info + 4, d.packet);
        W32(info + 8, d.status);
        CallGuest(ctx, d.fn, {info});
    }
    mem::FreeSystem(info);
}

void RunCallbacks(PPCContext& ctx) {
    std::vector<Callback> list;
    {
        std::lock_guard lock(g_lock);
        for (auto& [h, c] : g_callbacks) list.push_back(c);
    }
    for (const Callback& c : list) CallGuest(ctx, c.fn, {c.context});
}

// the host side: a frame at a time into the host's voice, keeping a few frames queued; the clock paces it without
// a device
auto NextSilentDeadline(std::chrono::steady_clock::time_point previous, std::chrono::steady_clock::time_point now) {
    return std::max(previous, now) + std::chrono::microseconds(1000000ull * kFrame / kRate);
}
void StartMixer() {
    StartHostThread("xaudio", [](PPCContext& ctx) {
        audio::OpenOutput();
        static_assert(kMasterChannels == audio::kChannels);
        std::vector<float> frame(size_t(kFrame) * kMasterChannels);
        uint32_t target = kQueueMin;
        AudioGlitchTrace glitch;
        AudioGraphTrace graph_trace(AudioGraphTrace::Now());uint64_t graph_block=0;
        const bool trace_graph=AudioGraphTrace::Enabled();
        const bool trace_glitch = AudioGlitchTrace::Enabled();
        g_glitch_active.store(trace_glitch, std::memory_order_relaxed);
        auto deadline = std::chrono::steady_clock::now();
        for (;;) {
            const bool graph_active=trace_graph&&graph_trace.Active(AudioGraphTrace::Now());
            if(trace_graph&&!graph_active)g_graph_active.store(false,std::memory_order_relaxed);
            uint32_t queued = audio::QueuedBuffers(); // also retries an unavailable output
            const bool output_ready = audio::GetOutputStatus().ready;
            if (trace_glitch && glitch.Active()) {
                glitch.Expire(AudioGlitchTrace::Now());
                if (!glitch.Active()) g_glitch_active.store(false, std::memory_order_relaxed);
            }
            if (output_ready) {
                deadline = std::chrono::steady_clock::now();
                if (queued == 0 && target < kQueueMax) target++;
                if (queued >= target) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    continue;
                }
            } else {
                deadline = NextSilentDeadline(deadline, std::chrono::steady_clock::now());
                std::this_thread::sleep_until(deadline);
            }
            const bool tracing = trace_glitch && glitch.Active();
            std::array<double, 5> at{};
            AudioGainUpdates gain_updates;
            if (tracing) at[0] = AudioGlitchTrace::Now();
            RunCallbacks(ctx);
            if (tracing) at[1] = AudioGlitchTrace::Now();
            AudioGraphBlock graph;graph.index=++graph_block;
            MixFrame(ctx, frame.data(), tracing ? &gain_updates : nullptr,graph_active?&graph:nullptr);
            if (tracing) at[2] = AudioGlitchTrace::Now();
            std::vector<Done> done;
            {
                std::lock_guard lock(g_lock);
                done.swap(g_done);
            }
            RunDone(ctx, done);
            if (tracing) at[3] = AudioGlitchTrace::Now();
            audio::Submit(frame.data(), kFrame);
            if (tracing) at[4] = AudioGlitchTrace::Now();
            if(graph_active)graph_trace.Record(graph,AudioGraphTrace::Now());
            if (tracing) {
                glitch.Record(at, queued, target, output_ready, gain_updates, frame.data(), kFrame, kMasterChannels);
                if (!glitch.Active()) g_glitch_active.store(false, std::memory_order_relaxed);
            }
        }
    });
}

// every stream's channels; libavcodec splits the packets between streams of two channels, an odd one last
uint32_t XmaChannels(uint32_t init) {
    uint32_t streams = R8(init + kXmaStreams);
    uint32_t total = 0;
    for (uint32_t i = 0; i < streams; i++) {
        uint32_t channels = R8(init + kXmaStream + i * kXmaStreamBytes + kXmaStreamChannels);
        if (channels == 1 && i + 1 < streams) LOGR("xaudio: XMA voice with a mono stream before its last one");
        total += channels;
    }
    return total;
}

// Voices are guest objects shaped like the library's: titles that inline a wrapper call the voice's methods through
// its vtables, which hold the wrappers the host replaces

struct Slot {
    uint32_t offset;
    uint32_t fn;
};

uint32_t MakeVtable(const std::vector<Slot>& slots) {
    uint32_t vt = mem::AllocSystem(kVtableBytes);
    std::memset(HostPtr(vt), 0, kVtableBytes);
    for (const Slot& s : slots)
        if (s.offset < kVtableBytes) W32(vt + s.offset, s.fn);
    return vt;
}

void SetEffectStateMethod(PPCContext& ctx, uint8_t*);
void GetFormatMethod(PPCContext& ctx, uint8_t*);
void SubmitBufferMethod(PPCContext& ctx, uint8_t*);

std::vector<Slot> VoiceSlots() {
    std::vector<Slot> s;
#ifdef SUB_XAudioVoice_AddRef
    s.push_back({XDK_XAudioVoiceSlot_AddRef, SYM(XAudioVoice_AddRef)});
#endif
#ifdef SUB_XAudioVoice_Release
    s.push_back({XDK_XAudioVoiceSlot_Release, SYM(XAudioVoice_Release)});
#endif
    // titles that inline it leave no wrapper to point at
    s.push_back({XDK_XAudioVoiceSlot_SetEffectState, dispatch::HostThunk(SetEffectStateMethod)});
    s.push_back({XDK_XAudioVoiceSlot_GetFormat, dispatch::HostThunk(GetFormatMethod)});
#ifdef SUB_XAudioVoice_SetEffectParam
    s.push_back({XDK_XAudioVoiceSlot_SetEffectParam, SYM(XAudioVoice_SetEffectParam)});
#endif
#ifdef SUB_XAudioVoice_SetVoiceOutput
    s.push_back({XDK_XAudioVoiceSlot_SetVoiceOutput, SYM(XAudioVoice_SetVoiceOutput)});
#endif
#ifdef SUB_XAudioVoice_SetVoiceOutputVolume
    s.push_back({XDK_XAudioVoiceSlot_SetVoiceOutputVolume, SYM(XAudioVoice_SetVoiceOutputVolume)});
#endif
#ifdef SUB_XAudioVoice_GetVoiceState
    s.push_back({XDK_XAudioVoiceSlot_GetVoiceState, SYM(XAudioVoice_GetVoiceState)});
#endif
#ifdef SUB_XAudioVoice_Stop
    s.push_back({XDK_XAudioVoiceSlot_Stop, SYM(XAudioVoice_Stop)});
#endif
#ifdef SUB_XAudioVoice_SetVolume
    s.push_back({XDK_XAudioVoiceSlot_SetVolume, SYM(XAudioVoice_SetVolume)});
#endif
    return s;
}

std::vector<Slot> SourceSlots() {
    std::vector<Slot> s;
#ifdef SUB_XAudioSourceVoice_SubmitPacket
    s.push_back({XDK_XAudioSourceSlot_SubmitPacket, SYM(XAudioSourceVoice_SubmitPacket)});
#endif
    s.push_back({XDK_XAudioSourceSlot_SubmitBuffer, dispatch::HostThunk(SubmitBufferMethod)});
#ifdef SUB_XAudioSourceVoice_Discontinuity
    s.push_back({XDK_XAudioSourceSlot_Discontinuity, SYM(XAudioSourceVoice_Discontinuity)});
#endif
#ifdef SUB_XAudioSourceVoice_GetPacketPosition
    s.push_back({XDK_XAudioSourceSlot_GetPacketPosition, SYM(XAudioSourceVoice_GetPacketPosition)});
#endif
#ifdef SUB_XAudioSourceVoice_SetPacketPosition
    s.push_back({XDK_XAudioSourceSlot_SetPacketPosition, SYM(XAudioSourceVoice_SetPacketPosition)});
#endif
#ifdef SUB_XAudioSourceVoice_SetPacketLoopCount
    s.push_back({XDK_XAudioSourceSlot_SetPacketLoopCount, SYM(XAudioSourceVoice_SetPacketLoopCount)});
#endif
#ifdef SUB_XAudioSourceVoice_GetStreamPosition
    s.push_back({XDK_XAudioSourceSlot_GetStreamPosition, SYM(XAudioSourceVoice_GetStreamPosition)});
#endif
#ifdef SUB_XAudioSourceVoice_SetPitch
    s.push_back({XDK_XAudioSourceSlot_SetPitch, SYM(XAudioSourceVoice_SetPitch)});
#endif
    return s;
}

// a build without the source part's place keeps plain handles
void ShapeVoice(uint32_t h) {
    constexpr uint32_t kSourcePart = XDK_XAudio_VoiceSourcePart;
    if constexpr (kSourcePart == xdk::kUnknown) return;
    static const uint32_t voice_vtable = MakeVtable(VoiceSlots());
    static const uint32_t source_vtable = MakeVtable(SourceSlots());
    W32(h, voice_vtable);
    W32(h + kSourcePart, h + kSourcePartAt);
    W32(h + kSourcePartAt, source_vtable);
}

uint32_t NewHandle() {
    uint32_t h = mem::AllocSystem(kHandleBytes);
    if (!h) return 0;
    std::memset(HostPtr(h), 0, kHandleBytes);
    ShapeVoice(h);
    return h;
}

void Remove(uint32_t handle) {
    Voice* v = Find(handle);
    if (!v) return;
    if (v == g_master) g_master = nullptr;
    uint32_t h = v->handle;
    for (Voice* o : g_order)
        std::erase_if(o->outputs, [v](const Output& out) { return out.dest == v; });
    g_order.erase(std::remove(g_order.begin(), g_order.end(), v), g_order.end());
    g_submix_order_dirty = true;
    g_voices.erase(h);
    mem::FreeSystem(h);
}

template <typename F>
uint64_t WithVoice(uint32_t handle, F f) {
    std::lock_guard lock(g_lock);
    Voice* v = Find(handle);
    return v ? f(*v) : kInvalidArg;
}

// (voice, effect, state): 0 bypasses it
uint64_t SetEffectState(const kernel::Args& a) {
    uint32_t index = a[1];
    uint32_t state = a[2];
    return WithVoice(a[0], [&](Voice& v) {
        if (v.reverb && v.reverb->index == index) v.reverb->enabled = state != 0;
        if (v.effect && v.effect->index == index) v.effect->enabled = state != 0;
        return kOk;
    });
}

void SetEffectStateMethod(PPCContext& ctx, uint8_t*) { ctx.r[3] = SetEffectState(kernel::Args{ctx}); }

// (voice, 8 bytes out): the mixer format {u8 float type, u8 channels, u16 0, u32 48000},
// independent of the source packet's codec and rate.
void GetFormatMethod(PPCContext& ctx, uint8_t*) {
    uint32_t out = uint32_t(ctx.r[4]);
    ctx.r[3] = WithVoice(uint32_t(ctx.r[3]), [&](Voice& v) {
        W8(out, uint8_t(kTypeFloat));
        W8(out + 1, uint8_t(v.channels));
        W16(out + 2, 0);
        W32(out + 4, kRate);
        return kOk;
    });
}

// (source part, {buffer, bytes, loops, loop start, loop end, ...}, flags)
void SubmitBufferMethod(PPCContext& ctx, uint8_t*) {
    uint32_t p = uint32_t(ctx.r[4]);
    ctx.r[3] = WithVoice(uint32_t(ctx.r[3]), [&](Voice& v) {
        Packet k;
        k.buffer = Virtual(R32(p + kPacketBuffer));
        k.bytes = R32(p + kPacketBytes);
        k.loops = R32(p + kPacketLoops);
        if (k.loops > kMaxLoops) k.loops = kLoopForever;
        k.loop_start = R32(p + kPacketLoopStart);
        k.loop_end = R32(p + kBufferLoopEnd);
        k.context = R32(p + kBufferPacketContext);
        if (!k.buffer || !k.bytes) return kInvalidArg;
        v.packets.push_back(k);
        if (TraceAudio<TraceEvent::Submit>())
            LOGR("xaudio trace: submit-buffer voice=%08X bytes=%u loops=%u queued=%zu", v.handle, k.bytes,
                 k.loops, v.packets.size());
        return kOk;
    });
}

// (voice, flags): one already playing stays as it is; a title without the deferred start call starts at once
uint64_t Start(uint32_t handle, uint32_t flags) {
#ifndef SUB_XAudioStartDeferredVoices
    flags &= ~kStartDeferred;
#endif
    return WithVoice(handle, [&](Voice& v) {
        v.ending = false;
        if (v.started) return kOk;
        v.pending = (flags & kStartDeferred) != 0;
        v.started = !v.pending;
        if(g_graph_active.load(std::memory_order_relaxed))++v.trace_starts;
        if (TraceAudio<TraceEvent::Start>())
            LOGR("xaudio trace: start voice=%08X flags=%X started=%u pending=%u queued=%zu", v.handle, flags,
                 unsigned(v.started), unsigned(v.pending), v.packets.size());
        return kOk;
    });
}

}  // namespace

// Engine

// (init, flags): the library's effect table is the title's to keep, the host mixer knows its reverb
HLE_FUNC(XAudioInitialize) {
    std::lock_guard lock(g_lock);
    g_engine_refs++;
    std::call_once(g_started, StartMixer);
    return kOk;
}

#ifdef SUB_XAudioShutDown
HLE_FUNC(XAudioShutDown) {
    std::lock_guard lock(g_lock);
    if (g_engine_refs) g_engine_refs--;
    return kOk;
}
#endif

#ifdef SUB_XAudioGetMasteringVoice
// (voice out): a guest object for its methods, what reaches it is the master mix
HLE_FUNC(XAudioGetMasteringVoice) {
    std::lock_guard lock(g_lock);
    if (!g_engine_refs) return kFail;
    if (!g_master) {
        auto v = std::make_unique<Voice>();
        v->channels = kMasterChannels;
        v->handle = NewHandle();
        if (!v->handle) return kFail;
        g_master = v.get();
        if (TraceAudio<TraceEvent::Master>())
            LOGR("xaudio trace: master voice=%08X channels=%u rate=%u", v->handle, v->channels, kRate);
        g_voices[v->handle] = std::move(v);
    }
    W32(a[0], g_master->handle);
    return kOk;
}
#endif

#ifdef SUB_XAudioStartDeferredVoices
HLE_FUNC(XAudioStartDeferredVoices) {
    std::lock_guard lock(g_lock);
    for (Voice* v : g_order) {
        v->started = v->started || v->pending;
        v->pending = false;
    }
    return kOk;
}
#endif

#ifdef SUB_XAudioRegisterRenderCallback
// (flags, fn, context, handle out): fn(context) each frame before it mixes
HLE_FUNC(XAudioRegisterRenderCallback) {
    std::lock_guard lock(g_lock);
    uint32_t h = g_next_callback++;
    g_callbacks[h] = {a[1], a[2]};
    if (a[3]) W32(a[3], h);
    return kOk;
}
#endif

#ifdef SUB_XAudioUnregisterRenderCallback
HLE_FUNC(XAudioUnregisterRenderCallback) {
    std::lock_guard lock(g_lock);
    g_callbacks.erase(a[0]);
    return kOk;
}
#endif

#ifdef SUB_XAudioRegisterEffects
// ({u8 count, entries of 12 bytes {u8 id out, size, create}}): ids from 0x80 as the library hands them out
HLE_FUNC(XAudioRegisterEffects) {
    std::lock_guard lock(g_lock);
    uint32_t n = R8(a[0]);
    uint32_t e = R32(a[0] + 4);
    for (uint32_t i = 0; i < n && e; i++) {
        uint32_t entry = e + i * 12;
        uint8_t id = uint8_t(g_next_effect++);
        W8(entry, id);
        g_effect_create[id] = R32(entry + kRegisteredCreate);
    }
    return kOk;
}
#endif

#ifdef SUB_XAudioUnregisterEffects
HLE_FUNC(XAudioUnregisterEffects) { return kOk; }
#endif

// Voices

#ifdef SUB_XAudioCreateSourceVoice
// (init, voice out)
HLE_FUNC(XAudioCreateSourceVoice) {
    uint32_t init = a[0];
    auto v = std::make_unique<Voice>();
    v->source = true;
    v->type = R8(init + kSourceType);
    if (v->type == kTypePcm || v->type == kTypePcm8 || v->type == kTypeFloat) {
        v->channels = R8(init + kPcmChannels);
        v->rate = R32(init + kPcmRate);
    } else if (v->type == kTypeXma) {
        v->channels = XmaChannels(init);
        v->rate = R32(init + kXmaStream);
        if (!v->channels || v->channels > kMaxChannels) return kInvalidArg;
        v->xma = std::make_unique<audio::XmaDecoder>(v->rate, v->channels);
    } else {
        LOGE("xaudio: source voice type %u not understood", v->type);
        return kInvalidArg;
    }
    if (!v->channels || v->channels > kMaxChannels || !v->rate) return kInvalidArg;
    v->outputs = DefaultOutputs(v->channels);
    ReadEffects(ctx, *v, R32(init + kSourceEffects));
    if constexpr (kSourceDoneCallback != xdk::kUnknown && kSourceDoneContext != xdk::kUnknown) {
        v->done_callback = R32(init + kSourceDoneCallback);
        v->done_context = R32(init + kSourceDoneContext);
    }
    std::lock_guard lock(g_lock);
    uint32_t h = NewHandle();
    if (!h) return kFail;
    v->handle = h;
    if (TraceAudio<TraceEvent::Source>()) {
        LOGR("xaudio trace: source voice=%08X type=%u channels=%u rate=%u callback=%u", h, unsigned(v->type),
             v->channels, v->rate, unsigned(v->done_callback != 0));
        TraceRouting(*v);
    }
    g_order.push_back(v.get());
    g_voices[h] = std::move(v);
    W32(a[1], h);
    return kOk;
}
#endif

#if defined(SUB_XAudioCreateSubmixVoice) || defined(SUB_XAudioCreateSubmixVoiceInner)
static uint32_t CreateSubmixVoice(PPCContext& ctx, uint32_t init, uint32_t voice_out) {
    auto v = std::make_unique<Voice>();
    v->channels = std::clamp<uint32_t>(R8(init + kSubmixChannels), 1, kMaxChannels);
    v->rate = R32(init + kSubmixRate);
    if (v->rate != kRate) LOGR("xaudio: submix at %u Hz mixes at %u", v->rate, kRate);
    v->mix.assign(size_t(kFrame) * v->channels, 0.0f);
    if (uint32_t effect = R8(init + kSubmixEffectChannels)) v->effect_channels = effect;
    ReadEffects(ctx, *v, R32(init + kSubmixEffects));
    std::lock_guard lock(g_lock);
    uint32_t output = R32(init + kSubmixOutput);
    v->outputs = output ? ReadOutputs(output) : DefaultOutputs(v->channels);
    g_submix_order_dirty = true;
    uint32_t h = NewHandle();
    if (!h) return kFail;
    v->handle = h;
    if (TraceAudio<TraceEvent::Submix>()) {
        LOGR("xaudio trace: submix voice=%08X channels=%u init_rate=%u effect_channels=%u", h, v->channels,
             v->rate, v->effect_channels);
        TraceRouting(*v);
    }
    g_order.push_back(v.get());
    g_voices[h] = std::move(v);
    W32(voice_out, h);
    return kOk;
}
#endif

#ifdef SUB_XAudioCreateSubmixVoice
// (init, voice out)
HLE_FUNC(XAudioCreateSubmixVoice) { return CreateSubmixVoice(ctx, a[0], a[1]); }
#endif

#ifdef SUB_XAudioCreateSubmixVoiceInner
// (init, 0, voice out): the function XAudioCreateSubmixVoice wraps in its lock, called by titles that inline the wrapper
HLE_FUNC(XAudioCreateSubmixVoiceInner) { return CreateSubmixVoice(ctx, a[0], a[2]); }
#endif

#ifdef SUB_XAudioVoice_AddRef
HLE_FUNC(XAudioVoice_AddRef) {
    std::lock_guard lock(g_lock);
    Voice* v = Find(a[0]);
    return v ? ++v->refs : 0;
}
#endif

#ifdef SUB_XAudioVoice_Release
// the count left; the voice goes at 0
HLE_FUNC(XAudioVoice_Release) {
    std::shared_ptr<GuestEffect> effect;
    {
        std::lock_guard lock(g_lock);
        Voice* v = Find(a[0]);
        if (!v) return 0;
        if (--v->refs) return v->refs;
        effect = v->effect;
        Remove(a[0]);
    }
    if (effect) ReleaseEffect(ctx, *effect);
    return 0;
}
#endif

#ifdef SUB_XAudioVoice_SetEffectState
HLE_FUNC(XAudioVoice_SetEffectState) { return SetEffectState(a); }
#endif

#ifdef SUB_XAudioVoice_SetEffectParam
// (voice, effect, param, type, value): native reverb 0 and I3DL2 1 take type 3, {data, bytes}.
HLE_FUNC(XAudioVoice_SetEffectParam) {
    constexpr uint32_t kTypeData = 3;
    constexpr uint32_t kReverbBytes = 0x30;
    uint32_t type = a[3];
    uint32_t param = a[2];
    uint32_t value = a[4];
    return WithVoice(a[0], [&](Voice& v) {
        if(type==1&&param<=6&&g_graph_active.load(std::memory_order_relaxed)) {
            const bool readable=value&&value<=UINT32_MAX-4&&mem::IsCommitted(value)&&mem::IsCommitted(value+3);
            const AudioGraphParam entry{v.handle,v.channels,a[1],param,value,readable?R32(value):0,readable};
            v.trace_params[param]=entry;v.trace_param_mask|=1u<<param;
            if(g_graph_param_total<g_graph_params.size()) {
                g_graph_params[g_graph_param_count++]=entry;++g_graph_param_total;
            }
        }
        if (!v.reverb || type != kTypeData || !value || R32(value + 4) != kReverbBytes) return kOk;
        if (param == 0) SetNativeReverb(*v.reverb, R32(value));
        else if (param == 1) SetReverb(*v.reverb, R32(value));
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioVoice_SetVoiceOutput
// (voice, output)
HLE_FUNC(XAudioVoice_SetVoiceOutput) {
    uint32_t output = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        ReplaceOutputs(v, output ? ReadOutputs(output) : DefaultOutputs(v.channels));
        if (TraceAudio<TraceEvent::Output>()) TraceRouting(v);
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioVoice_SetVoiceOutputVolume
// (voice, {u8 count, entries of {u8 output, {u8 count, entries of {u8 map entry, f32 volume}}}})
HLE_FUNC(XAudioVoice_SetVoiceOutputVolume) {
    uint32_t vol = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        uint32_t n = R8(vol);
        uint32_t e = R32(vol + 4);
        for (uint32_t i = 0; i < n && e; i++) {
            uint32_t out = R8(e + i * 8);
            uint32_t channels = R32(e + i * 8 + 4);
            if (out >= v.outputs.size() || !channels) continue;
            std::vector<MapEntry>& map = v.outputs[out].map;
            uint32_t m = R8(channels);
            uint32_t ce = R32(channels + 4);
            for (uint32_t k = 0; k < m && ce; k++) {
                uint32_t idx = R8(ce + k * 8);
                if (idx < map.size()) {
                    const float volume = GF(ce + k * 8 + 4);
                    if (g_glitch_active.load(std::memory_order_relaxed)) g_glitch_gains.Change(map[idx].volume, volume, true);
                    map[idx].volume = volume;
                }
            }
        }
        if (TraceAudio<TraceEvent::OutputVolume>()) TraceRouting(v);
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioVoice_GetVoiceState
// (voice, u8 state out)
HLE_FUNC(XAudioVoice_GetVoiceState) {
    uint32_t out = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        uint8_t state = v.pending ? kStateStarted : 0;
        if (v.started && !v.packets.empty()) state = kStatePlaying | kStateStarted;
        W8(out, state);
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioVoice_GetVolume
HLE_FUNC(XAudioVoice_GetVolume) {
    uint32_t out = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        uint32_t bits;
        std::memcpy(&bits, &v.volume, 4);
        W32(out, bits);
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioVoice_SetVolume
// (voice, f1 volume): linear
HLE_FUNC(XAudioVoice_SetVolume) {
    float volume = float(a.Float(0));
    return WithVoice(a[0], [&](Voice& v) {
        if (g_glitch_active.load(std::memory_order_relaxed)) g_glitch_gains.Change(v.volume, volume, false);
        v.volume = volume;
        if (TraceAudio<TraceEvent::Volume>())
            LOGR("xaudio trace: volume voice=%08X value=%g", v.handle, volume);
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioVoice_Stop
// (voice, flags): the position stays for a later Start
HLE_FUNC(XAudioVoice_Stop) {
    return WithVoice(a[0], [](Voice& v) {
        v.started = false;
        v.pending = false;
        v.ending = false;
        if (TraceAudio<TraceEvent::Stop>())
            LOGR("xaudio trace: stop voice=%08X queued=%zu", v.handle, v.packets.size());
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioSourceVoice_Start
// (voice, flags)
HLE_FUNC(XAudioSourceVoice_Start) { return Start(a[0], a[1]); }
#endif

#ifdef SUB_XAudioSourceVoice_StartInner
// (voice, flags): the function Start wraps in its lock, called by titles that inline the wrapper
HLE_FUNC(XAudioSourceVoice_StartInner) { return Start(a[0], a[1]); }
#endif

#ifdef SUB_XAudioSourceVoice_Discontinuity
// no more packets follow: the voice stops when the queued ones are played
HLE_FUNC(XAudioSourceVoice_Discontinuity) {
    return WithVoice(a[0], [](Voice& v) {
        v.ending = true;
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioSourceVoice_SubmitPacket
// (voice, packet, flags)
HLE_FUNC(XAudioSourceVoice_SubmitPacket) {
    uint32_t p = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        Packet k;
        k.buffer = Virtual(R32(p + kPacketBuffer));
        k.bytes = R32(p + kPacketBytes);
        k.loops = R32(p + kPacketLoops);
        if (k.loops > kMaxLoops) k.loops = kLoopForever;
        uint32_t align = v.type == kTypeXma ? 1 : BlockAlign(v);
        k.loop_start = R32(p + kPacketLoopStart) / align;
        uint32_t length = R32(p + kPacketLoopLength) / align;
        k.loop_end = length ? k.loop_start + length : 0;
        if constexpr (kPacketContext != xdk::kUnknown) k.context = R32(p + kPacketContext);
        if (!k.buffer || !k.bytes) return kInvalidArg;
        v.packets.push_back(k);
        if (TraceAudio<TraceEvent::Submit>())
            LOGR("xaudio trace: submit-packet voice=%08X bytes=%u frames=%u loops=%u queued=%zu", v.handle,
                 k.bytes, v.type == kTypeXma ? 0 : k.bytes / align, k.loops, v.packets.size());
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioSourceVoice_FlushPackets
// each packet's callback runs in the caller, as the console's does
HLE_FUNC(XAudioSourceVoice_FlushPackets) {
    std::vector<Done> done;
    uint64_t hr = WithVoice(a[0], [&](Voice& v) {
        if(g_graph_active.load(std::memory_order_relaxed))++v.trace_flushes;
        DropPackets(v, kAborted, done);
        v.frame = 0;
        v.xma_packet = 0;
        v.xma_flushed = false;
        // Cancellation starts a new compressed stream, unlike Stop/Start or queued continuation.
        if (v.xma) v.xma->Reset();
        v.pcm.clear();
        return kOk;
    });
    RunDone(ctx, done);
    return hr;
}
#endif

#ifdef SUB_XAudioSourceVoice_GetPacketPosition
// (voice, bytes out): into the current packet
HLE_FUNC(XAudioSourceVoice_GetPacketPosition) {
    uint32_t out = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        W32(out, uint32_t(v.frame) * BlockAlign(v));
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioSourceVoice_SetPacketPosition
// (voice, position in): PCM's byte offset is the first word of the pointed-to position.
HLE_FUNC(XAudioSourceVoice_SetPacketPosition) {
    uint32_t position = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        if (v.type != kTypeXma) v.frame = R32(position) / BlockAlign(v);
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioSourceVoice_SetPacketLoopCount
// (voice, count): the current packet's
HLE_FUNC(XAudioSourceVoice_SetPacketLoopCount) {
    uint32_t count = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        if (!v.packets.empty()) v.packets.front().loops = count > kMaxLoops ? kLoopForever : count;
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioSourceVoice_GetStreamPosition
// (voice, samples out): since the voice was made
HLE_FUNC(XAudioSourceVoice_GetStreamPosition) {
    uint32_t out = a[1];
    return WithVoice(a[0], [&](Voice& v) {
        W32(out, uint32_t(v.played));
        return kOk;
    });
}
#endif

#ifdef SUB_XAudioSourceVoice_SetPitch
// (voice, f1 pitch): octaves
HLE_FUNC(XAudioSourceVoice_SetPitch) {
    float pitch = float(a.Float(0));
    return WithVoice(a[0], [&](Voice& v) {
        v.pitch = std::clamp(pitch, -4.0f, 4.0f);
        if (TraceAudio<TraceEvent::Pitch>()) LOGR("xaudio trace: pitch voice=%08X octaves=%g", v.handle, v.pitch);
        return kOk;
    });
}
#endif

}  // namespace xaudio

#endif
