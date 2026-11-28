#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>

// Test the production host conversion and DSP without opening a playback device.
#include "../sdk/runtime/audio/xaudio2.cpp"

namespace logx {
void Write(Level, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    std::fputc('\n', stderr);
    va_end(ap);
}
}

int main() {
    audio::ReverbNative p{25, 5, 5, 6, 7, 27, 28, 8, 9, 8, 4, 6, 3,
                          5000, -6, -3, -4, -5, 1.5f, 0.75f, 27.432f};
    const auto n = audio::NativeParameters(p);
    assert(n.WetDryMix == 100 && n.ReflectionsDelay == 25);
    assert(n.ReverbDelay == 5 && n.RearDelay == 5);
    assert(n.PositionLeft == 6 && n.PositionRight == 7);
    assert(n.PositionMatrixLeft == 27 && n.PositionMatrixRight == 28);
    assert(n.EarlyDiffusion == 8 && n.LateDiffusion == 9);
    assert(n.LowEQGain == 8 && n.LowEQCutoff == 4);
    assert(n.HighEQGain == 6 && n.HighEQCutoff == 3);
    assert(n.RoomFilterFreq == 5000 && n.RoomFilterMain == -6 && n.RoomFilterHF == -3);
    assert(n.ReflectionsGain == -4 && n.ReverbGain == -5 && n.DecayTime == 1.5f);
    assert(n.Density == 75 && std::abs(n.RoomSize - 90) < 0.0001f);
#ifdef _WIN32
    assert(!n.DisableLateField);
#endif

    auto reverb = audio::MakeReverb(2, 6, 256);
    assert(reverb);
    reverb->SetNative(p);
    std::vector<float> in(reverb->InChannels() * 256, 0);
    std::vector<float> out(reverb->OutChannels() * 256, 0);
    size_t nonzero = 0;
    for (unsigned frame = 0; frame < 120; frame++) {
        std::fill(in.begin(), in.end(), 0);
        if (!frame) for (unsigned c = 0; c < reverb->InChannels(); c++) in[c] = 0.5f;
        reverb->Process(in.data(), out.data(), 256);
        for (float sample : out) { assert(std::isfinite(sample)); nonzero += sample != 0; }
    }
    assert(nonzero);
    std::printf("PASS: native reverb field mapping; production host DSP %u->%u channels, 30720 finite frames, %zu nonzero samples\n",
                reverb->InChannels(), reverb->OutChannels(), nonzero);
}
