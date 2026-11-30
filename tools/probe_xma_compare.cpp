// Offline comparison probe. Build against the production wrapper, or define
// C2_EDGE_FRAMES and link the pinned custom FFmpeg for length-prefixed raw frames.
// PCM remains float throughout; this never opens an audio device.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef C2_EDGE_FRAMES
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/intreadwrite.h>
}
#else
#include "audio/xma_decoder.h"
#include "core/log.h"
namespace logx {
void Write(Level, const char* fmt, ...) {
    va_list args; va_start(args, fmt); std::vfprintf(stderr, fmt, args); va_end(args);
    std::fputc('\n', stderr);
}
}
#endif

static void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main(int argc, char** argv) try {
    Require(argc >= 5 && argc <= 7, "usage: probe input rate channels output-prefix [cycles [drain-each]]");
    const unsigned cycles = argc >= 6 ? unsigned(std::stoul(argv[5])) : 1;
    const bool drain_each = argc == 7 && std::string(argv[6]) == "drain-each";
    Require(cycles >= 1 && cycles <= 3 && (argc != 7 || drain_each), "invalid repetition mode");
    const unsigned rate = unsigned(std::stoul(argv[2]));
    const unsigned channels = unsigned(std::stoul(argv[3]));
    Require(rate >= 8000 && rate <= 192000 && channels >= 1 && channels <= 2,
            "comparison supports one mono/stereo stream only");
    std::ifstream input(argv[1], std::ios::binary | std::ios::ate);
    Require(bool(input), "input open failed");
    const auto size = input.tellg();
    Require(size > 0 && size <= 64 * 1024 * 1024, "input size outside bound");
    std::vector<uint8_t> data(static_cast<size_t>(size));
    input.seekg(0); input.read(reinterpret_cast<char*>(data.data()), data.size());
    Require(bool(input), "input read failed");
    std::ofstream report(std::string(argv[4]) + ".json");
    Require(bool(report), "report open failed");
    std::vector<float> pcm;
    size_t errors = 0, blocks = 0, drained = 0;
    report << "{\"blocks\":[";
#ifdef C2_EDGE_FRAMES
    Require(cycles == 1 && !drain_each, "raw-frame repetition is specified in the input records");
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_XMAFRAMES);
    Require(codec != nullptr, "custom XMAFRAMES decoder unavailable");
    AVCodecContext* context = avcodec_alloc_context3(codec);
    AVPacket* packet = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    Require(context && packet && frame, "decoder allocation failed");
    context->sample_rate = int(rate);
    av_channel_layout_default(&context->ch_layout, int(channels));
    context->flags2 |= AV_CODEC_FLAG2_SKIP_MANUAL;
    Require(avcodec_open2(context, codec, nullptr) == 0, "decoder open failed");
    auto receive = [&]() {
        int status;
        while ((status = avcodec_receive_frame(context, frame)) == 0) {
            Require(frame->format == AV_SAMPLE_FMT_FLTP &&
                    frame->ch_layout.nb_channels == int(channels), "unexpected decoded format");
            for (int i = 0; i < frame->nb_samples; ++i)
                for (unsigned c = 0; c < channels; ++c)
                    pcm.push_back(reinterpret_cast<const float*>(frame->extended_data[c])[i]);
            unsigned start = 0, end = 0;
            if (auto* side = av_frame_get_side_data(frame, AV_FRAME_DATA_SKIP_SAMPLES)) {
                Require(side->size >= 10, "short skip-samples side data");
                start = AV_RL32(side->data); end = AV_RL32(side->data + 4);
            }
            report << "{\"samples\":" << frame->nb_samples << ",\"trim_start\":" << start
                   << ",\"trim_end\":" << end << "},";
            av_frame_unref(frame);
        }
        if (status != AVERROR(EAGAIN) && status != AVERROR_EOF) ++errors;
    };
    for (size_t at = 0; at < data.size(); ++blocks) {
        Require(data.size() - at >= 4, "truncated frame record");
        const uint32_t bytes = AV_RL32(data.data() + at); at += 4;
        Require(bytes >= 3 && bytes <= 8192 && bytes <= data.size() - at,
                "invalid frame record length");
        Require(av_new_packet(packet, int(bytes)) == 0, "packet allocation failed");
        std::copy_n(data.data() + at, bytes, packet->data); at += bytes;
        int status = avcodec_send_packet(context, packet);
        if (status == AVERROR(EAGAIN)) { receive(); status = avcodec_send_packet(context, packet); }
        if (status < 0) {
            ++errors;
            report << "{\"input_frame\":" << blocks << ",\"error\":" << status << "},";
        }
        receive(); av_packet_unref(packet);
    }
    const size_t before = pcm.size();
    Require(avcodec_send_packet(context, nullptr) >= 0, "drain send failed");
    receive(); drained = (pcm.size() - before) / channels;
    av_frame_free(&frame); av_packet_free(&packet); avcodec_free_context(&context);
#else
    Require(data.size() % audio::XmaDecoder::kPacketBytes == 0, "partial XMA packet");
    audio::XmaDecoder decoder(rate, channels);
    for (unsigned cycle = 0; cycle < cycles; ++cycle) {
        const size_t cycle_start = pcm.size();
        for (size_t at = 0; at < data.size(); at += audio::XmaDecoder::kPacketBytes, ++blocks) {
            const size_t before = pcm.size(); decoder.Packet(data.data() + at, pcm);
            report << "{\"samples\":" << (pcm.size() - before) / channels << "},";
        }
        if (drain_each) decoder.Flush(pcm);
        report << "{\"cycle\":" << cycle << ",\"cycle_samples\":" << (pcm.size() - cycle_start) / channels << "},";
    }
    if (!drain_each) {
        const size_t before = pcm.size(); decoder.Flush(pcm); drained = (pcm.size() - before) / channels;
    }
#endif
    size_t nonfinite = 0, overrange = 0, nonzero = 0;
    double peak = 0, square = 0;
    for (float value : pcm) {
        if (!std::isfinite(value)) { ++nonfinite; continue; }
        nonzero += value != 0; overrange += std::abs(value) > 1;
        peak = std::max(peak, double(std::abs(value))); square += double(value) * value;
    }
    report.precision(17);
    report << "null],\"input_blocks\":" << blocks << ",\"samples\":" << pcm.size() / channels
           << ",\"drained\":" << drained << ",\"errors\":" << errors
           << ",\"nonfinite\":" << nonfinite << ",\"overrange\":" << overrange
           << ",\"peak\":" << peak << ",\"rms\":" << (pcm.empty() ? 0 : std::sqrt(square / pcm.size()))
           << "}\n";
    std::ofstream output(std::string(argv[4]) + ".f32", std::ios::binary);
    output.write(reinterpret_cast<const char*>(pcm.data()), pcm.size() * sizeof(float));
    Require(bool(output) && bool(report), "output write failed");
    Require(nonzero && !nonfinite, "empty, silent or nonfinite decoded output");
    return errors ? 1 : 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "probe: %s\n", error.what()); return 2;
}
