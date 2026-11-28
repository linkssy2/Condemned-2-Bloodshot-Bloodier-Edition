// Read-only disassembly and optional function-kind audit using XEXRecomp's decoder.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "analysis.h"

int main(int argc, char** argv) {
    try {
        if (argc < 4 || argc > 5) {
            std::fprintf(stderr, "usage: ppc_dump game.xex start bytes [--analyze]\n");
            return 2;
        }
        std::ifstream file(argv[1], std::ios::binary);
        if (!file) throw std::runtime_error("cannot open input");
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)), {});
        xex::Image img;
        std::string error;
        if (!img.Load(data, error)) throw std::runtime_error(error);
        auto number = [](const char* text) {
            size_t end = 0;
            unsigned long long n = std::stoull(text, &end, 0);
            if (text[end] || n > 0xFFFFFFFFull) throw std::runtime_error("invalid 32-bit number");
            return uint32_t(n);
        };
        uint32_t start = number(argv[2]);
        uint32_t size = number(argv[3]);
        if ((start | size) & 3 || !size || !img.Contains(start, size))
            throw std::runtime_error("range must be aligned and inside image");
        if (argc == 5) {
            if (std::string(argv[4]) != "--analyze") throw std::runtime_error("unknown option");
            Config cfg;
            cfg.functions[start] = "probe";
            cfg.overridden.insert(start);
            Analysis an(img, cfg);
            an.Run();
            const auto& f = an.functions.at(start);
            const auto& body = an.Body(start);
            std::printf("function %08X kind=%u reg=%u instructions=%zu pdata_end=%08X\n",
                        start, unsigned(f.kind), f.reg, body.size(), f.pdata_end);
        }
        for (uint64_t a = start; a < uint64_t(start) + size; a += 4) {
            uint32_t word = img.U32(uint32_t(a));
            ppc::Insn i{uint32_t(a), word, ppc::Decode(word)};
            std::printf("%08X %08X %s\n", i.addr, word, ppc::Text(i).c_str());
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
