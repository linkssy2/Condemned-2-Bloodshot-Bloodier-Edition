#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace audio {

// XMA to PCM through libavcodec's XMA2 decoder; silence where FFmpeg's libraries are missing
class XmaDecoder {
public:
    static constexpr uint32_t kPacketBytes = 2048;

    XmaDecoder(uint32_t rate, uint32_t channels);
    ~XmaDecoder();
    // one XMA packet; 16 bit samples, interleaved, appended to pcm
    void Packet(const uint8_t* packet, std::vector<int16_t>& pcm);
    // Floating-point mixer output preserves decoded headroom before voice gain.
    void Packet(const uint8_t* packet, std::vector<float>& pcm);
    // the samples the decoder holds back, once the input has run dry; the next packet starts a new stream
    void Flush(std::vector<int16_t>& pcm);
    void Flush(std::vector<float>& pcm);
    // Cancel the stream without emitting its delayed samples; retain the codec allocation.
    void Reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace audio
