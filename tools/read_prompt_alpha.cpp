#include "gpu/xenos_format.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

// Read-only texture evidence, using the production untile/endian path.
int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        std::ifstream file(argv[i], std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), {});
        if (bytes.size() < 52) return 1;
        uint32_t fetch[6];
        for (unsigned j = 0; j < 6; ++j) {
            const auto* p = bytes.data() + 28 + j * 4;
            fetch[j] = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
        }
        auto texture = xenos::DecodeTextureFetch(fetch);
        if (texture.base || texture.mip_base || texture.mip_max) return 2;
        const auto level = xenos::Levels(texture).front();
        if (level.face_stride > bytes.size() - 52) return 3;
        std::vector<uint8_t> rows;
        uint32_t pitch;
        xenos::LoadLevel(bytes.data() + 52, texture, level, 0, rows, pitch);
        if (texture.format == xenos::TexFormat::k_DXT4_5) {
            std::ofstream raw(std::string(argv[i]) + ".bc3", std::ios::binary);
            raw.write(reinterpret_cast<const char*>(rows.data()), rows.size());
        }
        std::vector<uint8_t> alpha(texture.width * texture.height);
        for (unsigned y = 0; y < texture.height; ++y) for (unsigned x = 0; x < texture.width; ++x) {
            uint8_t value;
            if (texture.format == xenos::TexFormat::k_8_8_8_8 && texture.swizzle[3] < 4)
                value = rows[y * pitch + x * 4 + texture.swizzle[3]];
            else if (texture.format == xenos::TexFormat::k_DXT2_3 && texture.swizzle[3] == 3) {
                const unsigned pixel = (y % 4) * 4 + x % 4;
                value = ((rows[(y / 4) * pitch + (x / 4) * 16 + pixel / 2] >> ((pixel % 2) * 4)) & 15) * 17;
            } else if (texture.format == xenos::TexFormat::k_DXT4_5 && texture.swizzle[3] == 3) {
                const uint8_t* block = rows.data() + (y / 4) * pitch + (x / 4) * 16;
                uint8_t table[8] = {block[0], block[1]};
                const unsigned divisor = block[0] > block[1] ? 7 : 5;
                for (unsigned j = 1; j < divisor; ++j) table[j + 1] = ((divisor - j) * block[0] + j * block[1]) / divisor;
                if (divisor == 5) { table[6] = 0; table[7] = 255; }
                uint64_t indices = 0;
                for (unsigned j = 0; j < 6; ++j) indices |= uint64_t(block[2 + j]) << (j * 8);
                value = table[(indices >> (((y % 4) * 4 + x % 4) * 3)) & 7];
            } else return 4;
            alpha[y * texture.width + x] = value;
        }
        std::printf("%s: %ux%u format=%u endian=%u swizzle=%u,%u,%u,%u\n", argv[i], texture.width, texture.height,
            unsigned(texture.format), unsigned(texture.endian), texture.swizzle[0], texture.swizzle[1], texture.swizzle[2], texture.swizzle[3]);
        for (unsigned threshold : {1u, 16u, 64u, 128u, 254u}) {
            unsigned x0 = texture.width, y0 = texture.height, x1 = 0, y1 = 0, count = 0;
            for (unsigned y = 0; y < texture.height; ++y) for (unsigned x = 0; x < texture.width; ++x)
                if (alpha[y * texture.width + x] >= threshold) {
                    x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 1); y1 = std::max(y1, y + 1); ++count;
                }
            std::printf("  alpha>=%u: [%u,%u,%u,%u) pixels=%u\n", threshold, x0, y0, x1, y1, count);
        }
        std::ofstream out(std::string(argv[i]) + ".alpha.pgm", std::ios::binary);
        out << "P5\n" << texture.width << " " << texture.height << "\n255\n";
        out.write(reinterpret_cast<const char*>(alpha.data()), alpha.size());
    }
}
