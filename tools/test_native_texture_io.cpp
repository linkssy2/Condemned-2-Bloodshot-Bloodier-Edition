#include "gpu/texturedumper.cpp"
#include <cassert>
#include <cstdarg>
namespace { std::filesystem::path fixture; app::Settings settings; unsigned checks = 0;
void Check(bool value) { ++checks; if (!value) { std::fprintf(stderr, "FAIL native texture check %u\n", checks); std::exit(1); } } }
namespace app { std::filesystem::path ExeDir() { return fixture; } Settings& Get() { return settings; } }
namespace logx { void Write(Level, const char*, ...) {} }
namespace gpu { uint64_t Hash64(const void*, size_t, uint64_t) { return 1; } }
int main(int argc, char** argv) {
    using namespace gpu::texturedumper;
    Check(argc == 2); fixture = argv[1]; Check(!fs::exists(fixture)); fs::create_directories(fixture);
    Image source{DXGI_FORMAT_R8G8B8A8_UNORM, 3, 2, {{std::vector<uint8_t>(24), 12}}};
    for (size_t i=0; i<24; ++i) source.levels[0].px[i] = uint8_t(i * 9);
    WritePng(fixture / "rgba.png", source);
    Image loaded; Check(ReadPng(fixture / "rgba.png", loaded));
    Check(loaded.width == 3 && loaded.height == 2 && loaded.format == DXGI_FORMAT_B8G8R8A8_UNORM);
    for (size_t i=0; i<24; ++i) Check(loaded.levels[0].px[i] == source.levels[0].px[(i%4==0)?i+2:(i%4==2)?i-2:i]);
    auto before = fs::file_size(fixture / "rgba.png"); WritePng(fixture / "rgba.png", source);
    Check(fs::file_size(fixture / "rgba.png") == before);
    Check(!ReadPng(fixture / "missing.png", loaded));
    for (auto format : {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC2_UNORM, DXGI_FORMAT_BC3_UNORM}) {
        const bool bc1 = format == DXGI_FORMAT_BC1_UNORM;
        std::vector<uint8_t> block(bc1 ? 8 : 16);
        size_t color = bc1 ? 0 : 8; block[color]=0; block[color+1]=0xf8;
        if (format == DXGI_FORMAT_BC2_UNORM) std::fill(block.begin(), block.begin()+8, 255);
        if (format == DXGI_FORMAT_BC3_UNORM) block[0]=255;
        // A partial edge block exercises clipped rows/columns without overwriting the PNG buffer.
        Image compressed{format, 3, 2, {{block, uint32_t(block.size())}}};
        auto path = fixture / (std::to_string(format) + ".png"); WritePng(path, compressed);
        Image decoded; Check(ReadPng(path, decoded));
        for (size_t i=0; i<24; i+=4) { Check(decoded.levels[0].px[i]==0); Check(decoded.levels[0].px[i+1]==0); Check(decoded.levels[0].px[i+2]==255); Check(decoded.levels[0].px[i+3]==255); }
    }
    // Native recursive change detection notices child creation and replacement without touching a live pack.
    g.pack_dir = fixture / "pack"; fs::create_directories(g.pack_dir); EnsureWatch();
    auto now = Clock::now(); NoteFolderChange(now); g.changed.reset();
    fs::create_directories(g.pack_dir / "nested"); std::ofstream(g.pack_dir / "nested/new.png") << "a";
    NoteFolderChange(now + std::chrono::seconds(1)); Check(g.changed.has_value());
    g.changed.reset(); std::ofstream(g.pack_dir / "nested/new.png", std::ios::app) << "b";
    NoteFolderChange(now + std::chrono::seconds(2)); Check(g.changed.has_value());
    std::printf("PASS %u native texture PNG/BC/poll checks\n", checks);
}
