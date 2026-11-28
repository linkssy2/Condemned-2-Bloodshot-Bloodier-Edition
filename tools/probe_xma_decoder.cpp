// Read-only probe through the production decoder. No audio device is opened.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include "audio/xma_decoder.h"
#include "core/log.h"

namespace logx {
void Write(Level, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(stderr, fmt, ap);
    std::fputc('\n', stderr);
    va_end(ap);
}
}

int main(int argc, char** argv) {
    if (argc != 6 && argc != 7) return 2;
    const auto offset = std::strtoull(argv[2], nullptr, 0);
    const auto bytes = std::strtoull(argv[3], nullptr, 0);
    const auto rate = unsigned(std::strtoul(argv[4], nullptr, 0));
    const auto channels = unsigned(std::strtoul(argv[5], nullptr, 0));
    if (!bytes || bytes % audio::XmaDecoder::kPacketBytes || bytes > 1024 * 1024 ||
        !rate || !channels || channels > 8) return 2;
    std::ifstream file(argv[1], std::ios::binary | std::ios::ate);
    if (!file || offset > uint64_t(file.tellg()) || bytes > uint64_t(file.tellg()) - offset) return 2;
    std::vector<uint8_t> data(bytes);
    file.seekg(offset);
    if (!file.read(reinterpret_cast<char*>(data.data()), data.size())) return 2;
    audio::XmaDecoder decoder(rate, channels);
    std::vector<int16_t> pcm;
    for (size_t at = 0; at < data.size(); at += audio::XmaDecoder::kPacketBytes) {
        decoder.Packet(data.data() + at, pcm);
        std::printf("packet=%zu frames=%zu\n", at / audio::XmaDecoder::kPacketBytes, pcm.size() / channels);
    }
    decoder.Flush(pcm);
    size_t nonzero = 0;
    double square = 0;
    int peak = 0;
    for (auto x : pcm) { nonzero += x != 0; square += double(x) * x; peak = std::max(peak, std::abs(int(x))); }
    std::printf("frames=%zu nonzero=%zu peak=%d rms=%g\n", pcm.size() / channels, nonzero, peak,
                pcm.empty() ? 0 : std::sqrt(square / pcm.size()));
    if (argc == 7) {
        // Optional diagnostic preview, never more than five seconds or a live audio device.
        const auto samples=std::min(pcm.size(),size_t(rate)*channels*5);
        const auto data_bytes=uint32_t(samples*2);
        std::ofstream out(argv[6],std::ios::binary);
        auto word=[&](uint32_t value,unsigned bytes){for(unsigned i=0;i<bytes;++i)out.put(char(value>>(8*i)));};
        out.write("RIFF",4);word(36+data_bytes,4);out.write("WAVEfmt ",8);word(16,4);
        word(1,2);word(channels,2);word(rate,4);word(rate*channels*2,4);word(channels*2,2);word(16,2);
        out.write("data",4);word(data_bytes,4);
        for(size_t i=0;i<samples;++i)word(uint16_t(pcm[i]),2);
        out.close();
        if(!out)return 3;
        std::printf("preview=%s frames=%zu rate=%u channels=%u\n",argv[6],samples/channels,rate,channels);
    }
    return 0;
}
