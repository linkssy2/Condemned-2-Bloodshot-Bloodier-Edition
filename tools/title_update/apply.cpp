// Offline title-update preparation using the active XEXRecomp image loader.
// Delta format reference: Xenia cpu/xex_module.cc and cpu/lzx.cc (BSD-3-Clause).
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#else
#include "kernel/crypto.h"
#endif
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include "mspack/mspack.h"
#include "mspack/lzx.h"
// Keep AES and XEX parsing identical to the SDK without expanding its runtime API.
#include "../../sdk/runtime/xex/xex.cpp"

using Bytes = std::vector<uint8_t>;
void Check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
void Range(size_t off, size_t size, size_t limit) {
    Check(off <= limit && size <= limit - off, "Input or output range is invalid");
}
uint32_t U32(const Bytes& b, size_t o) { Range(o, 4, b.size()); return xex::Be32(b.data() + o); }
uint16_t U16(const Bytes& b, size_t o) { Range(o, 2, b.size()); return xex::Be16(b.data() + o); }
void Put32(Bytes& b, size_t o, uint32_t v) {
    Range(o, 4, b.size()); for (int n = 0; n != 4; ++n) b[o + n] = uint8_t(v >> (24 - n * 8));
}
Bytes Read(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    Check(bool(in), "Cannot open input");
    auto size = in.tellg(); Check(size >= 24 && size <= 64 * 1024 * 1024, "Unexpected input size");
    Bytes data(static_cast<size_t>(size)); in.seekg(0);
    Check(bool(in.read(reinterpret_cast<char*>(data.data()), size)), "Cannot read input"); return data;
}
std::array<uint8_t, 20> Sha1(const uint8_t* data, size_t size) {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    Check(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA1_ALGORITHM, nullptr, 0) >= 0, "SHA1 provider failed");
    std::array<uint8_t, 20> hash{};
    auto result = BCryptHash(algorithm, nullptr, 0, const_cast<uint8_t*>(data), ULONG(size), hash.data(), ULONG(hash.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    Check(result >= 0, "SHA1 failed"); return hash;
#else
    std::array<uint8_t, 116> context{};
    std::array<uint8_t, 20> hash{};
    crypto::ShaInit(context.data());
    crypto::ShaUpdate(context.data(), data, size);
    crypto::ShaFinal(context.data(), hash.data());
    return hash;
#endif
}
void CheckHash(const Bytes& data, size_t offset, size_t size, const uint8_t* expected) {
    Range(offset, size, data.size()); auto hash = Sha1(data.data() + offset, size);
    Check(std::equal(hash.begin(), hash.end(), expected), "Source signature or patch block SHA1 mismatch");
}
uint32_t Header(const Bytes& b, uint32_t key) {
    for (uint32_t i = 0; i < U32(b, 20); ++i)
        if (U32(b, 24 + size_t(i) * 8) == key) return U32(b, 28 + size_t(i) * 8);
    throw std::runtime_error("Required XEX optional header is absent");
}
std::array<uint8_t, 16> DecryptKey(const uint8_t* key, const Bytes& data, size_t offset) {
    Range(offset, 16, data.size()); std::array<uint8_t, 16> result{};
    std::copy_n(data.data() + offset, 16, result.data()); xex::Aes128(key).DecryptBlock(result.data()); return result;
}
struct MemoryFile { uint8_t* data; size_t size; size_t offset = 0; };
int MemoryRead(mspack_file* opaque, void* data, int count) {
    auto& file = *reinterpret_cast<MemoryFile*>(opaque);
    if (count < 0) return -1;
    size_t size = std::min(size_t(count), file.size - file.offset);
    std::memcpy(data, file.data + file.offset, size); file.offset += size; return int(size);
}
int MemoryWrite(mspack_file* opaque, void* data, int count) {
    auto& file = *reinterpret_cast<MemoryFile*>(opaque);
    if (count < 0) return -1;
    size_t size = std::min(size_t(count), file.size - file.offset);
    std::memcpy(file.data + file.offset, data, size); file.offset += size; return int(size);
}
extern "C" void xenia_log(const char* format, ...) {
    va_list args; va_start(args, format); std::vfprintf(stderr, format, args); va_end(args); std::fputc('\n', stderr);
}
Bytes DeltaDecode(const uint8_t* compressed, size_t size, uint32_t window, const uint8_t* reference, size_t output_size) {
    Check(window >= 32768 && window <= (1u << 21) && !(window & (window - 1)) && output_size <= window,
          "Invalid LZX reference window");
    int bits = 0; for (auto n = window; n > 1; n >>= 1) ++bits;
    Bytes output(output_size);
    MemoryFile source{const_cast<uint8_t*>(compressed), size}, target{output.data(), output.size()};
    mspack_system system{};
    system.read = MemoryRead; system.write = MemoryWrite;
    system.alloc = [](mspack_system*, size_t n) { return std::calloc(n, 1); };
    system.free = std::free;
    system.copy = [](void* a, void* b, size_t n) { std::memcpy(b, a, n); };
    auto* decoder = lzxd_init(&system, reinterpret_cast<mspack_file*>(&source), reinterpret_cast<mspack_file*>(&target),
                              bits, 0, 0x8000, static_cast<off_t>(output_size), 0);
    Check(decoder != nullptr, "LZX initialization failed");
    std::memset(decoder->window, 0, window - output_size);
    std::memcpy(decoder->window + window - output_size, reference, output_size);
    decoder->ref_data_size = window;
    int result = lzxd_decompress(decoder, static_cast<off_t>(output_size)); lzxd_free(decoder);
    Check(result == 0 && target.offset == output_size, "LZX delta decompression failed"); return output;
}
size_t ApplyDelta(const Bytes& patch, size_t begin, size_t size, uint32_t window, Bytes& target) {
    Range(begin, size, patch.size()); size_t end = begin + size, count = 0;
    for (size_t at = begin; at < end;) {
        Range(at, 12, end);
        uint32_t old = U32(patch, at), destination = U32(patch, at + 4);
        uint16_t length = U16(patch, at + 8), compressed = U16(patch, at + 10);
        if (!(old | destination | length | compressed)) break;
        Range(destination, length, target.size());
        if (!compressed) std::memset(target.data() + destination, 0, length);
        else {
            Range(old, length, target.size());
            if (compressed == 1) std::memmove(target.data() + destination, target.data() + old, length);
            else {
                Range(at + 12, compressed, end);
                auto decoded = DeltaDecode(patch.data() + at + 12, compressed, window, target.data() + old, length);
                std::copy(decoded.begin(), decoded.end(), target.begin() + destination);
            }
        }
        ++count; at += 12 + (compressed > 1 ? compressed : 0);
    }
    return count;
}
void Relocate(Bytes& image, size_t target_size, size_t source, size_t count, size_t destination) {
    Range(source, count, image.size()); Range(destination, count, target_size);
    image.resize(std::max(image.size(), target_size));
    if (source) std::memmove(image.data() + destination, image.data() + source, count);
    if (target_size < image.size()) std::fill(image.begin() + target_size, image.end(), 0);
}
int main(int argc, char** argv) try {
    Check(argc == 4, "Usage: apply-title-update base.xex default.xexp output.xex");
    Check(!std::filesystem::exists(argv[3]), "Output already exists; refusing to overwrite");
    Bytes original = Read(argv[1]), patch = Read(argv[2]);
    Check(U32(original, 0) == 0x58455832 && U32(patch, 0) == 0x58455832 && U32(patch, 4) == 0x50,
          "Expected base XEX and delta patch XEX");
    auto descriptor = Header(patch, 0x5FF), format = Header(patch, 0x3FF);
    Range(descriptor, U32(patch, descriptor), patch.size()); Range(format, 36, patch.size());
    Check(U16(patch, format + 6) == 3, "Expected delta compression");
    auto source_version = U32(patch, descriptor + 8), target_version = U32(patch, descriptor + 4);
    Check(U32(original, Header(original, 0x40006) + 4) == source_version, "Base version differs from delta source version");
    auto security = U32(original, 16);
    CheckHash(original, security + 8, 256, patch.data() + descriptor + 12);
    xex::Image image; std::string error;
    Check(image.Load(original, error), error.empty() ? "Base XEX did not load" : error.c_str());
    auto old_key = DecryptKey(xex::kRetailKey, original, security + 0x150);
    Bytes header = image.header;
    auto header_size = U32(patch, descriptor + 0x30), window = U32(patch, format + 8);
    Relocate(header, header_size, U32(patch, descriptor + 0x34), U32(patch, descriptor + 0x38), U32(patch, descriptor + 0x3C));
    size_t header_records = ApplyDelta(patch, descriptor + 0x4C, U16(patch, descriptor + 0x56) + 12, window, header);
    header.resize(header_size); security = U32(header, 16);
    auto new_key = DecryptKey(xex::kRetailKey, header, security + 0x150);
    auto check_key = DecryptKey(new_key.data(), patch, descriptor + 0x20);
    Check(check_key == old_key, "Delta image key does not match the base image");
    auto patch_key = DecryptKey(new_key.data(), patch, U32(patch, 16) + 0x150);
    auto image_size = U32(header, security + 4), payload_offset = U32(patch, 8);
    Check(image_size <= 64 * 1024 * 1024, "Unexpected patched image size");
    Range(payload_offset, 0, patch.size()); Bytes payload(patch.begin() + payload_offset, patch.end());
    if (U16(patch, format + 4) == 1) {
        Check(payload.size() % 16 == 0, "Encrypted patch is not block-aligned");
        xex::Aes128(patch_key.data()).DecryptCbc(payload.data(), payload.size());
    } else Check(U16(patch, format + 4) == 0, "Unsupported encryption type");
    Relocate(image.memory, std::max<size_t>(image_size, image.memory.size()), U32(patch, descriptor + 0x40),
             U32(patch, descriptor + 0x44), U32(patch, descriptor + 0x48));
    size_t image_end = U32(patch, descriptor + 0x48) + size_t(U32(patch, descriptor + 0x44));
    if (image_end < image.memory.size()) std::fill(image.memory.begin() + image_end, image.memory.end(), 0);
    size_t offset = 0, blocks = 0, records = 0;
    uint32_t block_size = U32(patch, format + 12); std::array<uint8_t, 20> block_hash{};
    std::copy_n(patch.data() + format + 16, 20, block_hash.data());
    while (block_size) {
        Check(block_size >= 24, "Patch block is too short"); Range(offset, block_size, payload.size());
        CheckHash(payload, offset, block_size, block_hash.data());
        uint32_t next_size = U32(payload, offset); std::copy_n(payload.data() + offset + 4, 20, block_hash.data());
        records += ApplyDelta(payload, offset + 24, block_size - 24, window, image.memory);
        ++blocks; offset += block_size; block_size = next_size;
    }
    image.memory.resize(image_size);
    Check(U32(header, Header(header, 0x40006) + 4) == target_version, "Patched target version mismatch");
    // Local normalized XEX: preserve patched metadata, store the decoded image without encryption.
    auto output_format = Header(header, 0x3FF); Put32(header, output_format, 8); Put32(header, output_format + 4, 0);
    Put32(header, 8, uint32_t(header.size()));
    Bytes output = header; output.insert(output.end(), image.memory.begin(), image.memory.end());
    xex::Image verified; error.clear(); Check(verified.Load(output, error), "Normalized XEX reload failed");
    Check(verified.memory == image.memory && verified.title_id == image.title_id, "Normalized XEX round-trip differs");
    std::ofstream out(argv[3], std::ios::binary); Check(bool(out), "Cannot create output XEX");
    Check(bool(out.write(reinterpret_cast<const char*>(output.data()), output.size())), "Cannot write output XEX");
    out.close(); Check(bool(out), "Cannot finish output XEX");
    std::cout << "Patched source version 0x" << std::hex << source_version << " to 0x" << target_version
              << "; entry 0x" << verified.entry << "; title 0x" << verified.title_id << std::dec
              << "; header records " << header_records << "; image records " << records
              << "; SHA1-verified patch blocks " << blocks << "; image bytes " << image_size << '\n';
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
