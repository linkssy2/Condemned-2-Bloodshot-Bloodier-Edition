#pragma once
// The host's audio: an XAudio2 voice the engine's mix plays through, and XAudio2's reverb run as a processor
#include <cstdint>
#include <memory>

namespace audio {

constexpr uint32_t kOutputRate = 48000;
// the console's master: front left, front right, centre, sub, back left, back right
constexpr uint32_t kChannels = 6;

// false and silent when no device opens
bool OpenOutput();
uint32_t QueuedBuffers();
// interleaved float frames of kChannels, played as the audio output setting says
void Submit(const float* samples, uint32_t frames);
// stereo float frames on the front pair, for game copies of the XAudio HLE that fold to stereo themselves
void SubmitStereo(const float* samples, uint32_t frames);

// the audio output setting, any thread; a change applies at the next submit
constexpr uint32_t kOutputAuto = 0;  // choose the output endpoint's supported speaker layout
constexpr uint32_t kOutputStereo = 1;
constexpr uint32_t kOutputSurround = 2;
constexpr uint32_t kOutputMono = 3;
constexpr uint32_t kOutputSurround71 = 4; // six-channel source expanded across back and side pairs
constexpr uint32_t kOutputMax = kOutputSurround71;
struct OutputStatus {
    uint32_t requested_mode = kOutputAuto;
    uint32_t active_mode = kOutputStereo;
    uint32_t device_channels = 0;
    uint32_t device_mask = 0;
    bool ready = false;
    bool expanded = false; // 5.1 source routed to a 7.1 endpoint, not discrete 7.1 source content
    bool fallback = false;
    bool pending = false;
    int32_t error = 0; // last output configuration/submit failure, HRESULT; zero on success
};
OutputStatus GetOutputStatus();
void SetOutputMode(uint32_t mode);
// the host voice stops, so its queue stops draining and the mixer waits
void SetPaused(bool paused);

// I3DL2 reverb parameters as the XDK's reverb takes them
struct I3dl2 {
    int32_t room;
    int32_t room_hf;
    float rolloff;
    float decay;
    float decay_hf;
    int32_t reflections;
    float reflections_delay;
    int32_t reverb;
    float reverb_delay;
    float diffusion;
    float density;
    float hf_reference;
};

// The XDK's native reverb parameter block (parameter 0), without a wet/dry field.
struct ReverbNative {
    uint32_t reflections_delay;
    uint8_t reverb_delay, rear_delay;
    uint8_t position_left, position_right, position_matrix_left, position_matrix_right;
    uint8_t early_diffusion, late_diffusion, low_eq_gain, low_eq_cutoff, high_eq_gain, high_eq_cutoff;
    float room_filter_freq, room_filter_main, room_filter_hf, reflections_gain, reverb_gain;
    float decay_time, density, room_size; // seconds, fraction, meters
};

class Reverb {
public:
    virtual ~Reverb() = default;
    virtual uint32_t InChannels() const = 0;
    virtual uint32_t OutChannels() const = 0;
    virtual void Set(const I3dl2& p) = 0;
    virtual void SetNative(const ReverbNative& p) = 0;
    // interleaved float, frames at most what it was made for
    virtual void Process(const float* in, float* out, uint32_t frames) = 0;
};

// a reverb as near the channels in and out as the host's takes; null when none can be made
std::unique_ptr<Reverb> MakeReverb(uint32_t in, uint32_t out, uint32_t frames);

}  // namespace audio
