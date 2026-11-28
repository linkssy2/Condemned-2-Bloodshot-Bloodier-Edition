// Run the production Create and CreateContent bodies against isolated packages.
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using Args = std::array<uint32_t, 9>;
constexpr uint32_t kErrorSuccess = 0, kErrorPathNotFound = 3;
constexpr uint32_t kErrorInvalidParameter = 87, kErrorAlreadyExists = 183;
constexpr uint32_t kCreateNew = 1, kCreateAlways = 2, kOpenExisting = 3;
constexpr uint32_t kOpenAlways = 4, kTruncateExisting = 5;
constexpr uint32_t kCreated = 1, kOpened = 2;
constexpr const char* kContentInfo = "package-info.txt";
static fs::path package;
static uint32_t disposition, license, completed, overlap;
static unsigned mounts, links, passed, failed;
static bool arguments_valid;

static std::string ReadCString(uint32_t at) {
    arguments_valid &= at == 0x1000;
    return "SaveGame";
}
static std::string PackagePath(uint32_t user, uint32_t data) {
    arguments_valid &= user == 0 && data == 0x2000;
    return "\\Device\\Test\\Content";
}
static fs::path PackageFolder(uint32_t user, uint32_t data, bool make) {
    arguments_valid &= user == 0 && data == 0x2000 && make;
    return package;
}
static std::string DisplayNameOf(uint32_t data) {
    arguments_valid &= data == 0x2000;
    return "Test Save";
}
static std::string FileNameOf(uint32_t data) {
    arguments_valid &= data == 0x2000;
    return "save.dat";
}
struct Package { std::string display; };
static Package ReadPackage(const fs::path&) { return {"Test Save"}; }
static fs::path LegacyName(const fs::path& folder) { return folder.string() + ".name"; }
static void MountFolder(const std::string& console, const std::string& host) {
    arguments_valid &= console == "\\Device\\Test\\Content" && host == package.string();
    ++mounts;
}
static void CreateSymbolicLink(const std::string& root, const std::string& console) {
    arguments_valid &= root == "\\??\\SaveGame:" && console == "\\Device\\Test\\Content";
    ++links;
}
static void W32(uint32_t at, uint32_t value) {
    if (at == 0x3000) disposition = value;
    else if (at == 0x3004) license = value;
    else arguments_valid = false;
}
static uint32_t Complete(uint32_t at, uint32_t result) {
    overlap = at;
    completed = result;
    return at ? 997 : result;
}

#include "production_content_flags.inc"

static void Case(const fs::path& scratch, unsigned index, uint32_t flags, bool exists,
                 uint32_t expected, bool asynchronous = false) {
    package = scratch / ("case-" + std::to_string(index));
    if (fs::exists(package)) throw std::runtime_error("test package already exists");
    if (exists) {
        fs::create_directory(package);
        std::ofstream(package / "previous-save") << "preserve unless replacing";
    }
    disposition = license = completed = overlap = 0xBAD;
    mounts = links = 0;
    arguments_valid = true;
    Args args{0, 0x1000, 0x2000, flags, 0x3000, 0x3004, 0, 0, 0};
    uint32_t result = CreateContent(args, asynchronous ? 0x4000 : 0);
    bool success = expected == 0;
    bool replaces = (flags & 0xF) == 2 || (flags & 0xF) == 5;
    bool marker_expected = exists && !(success && replaces);
    bool ok = arguments_valid && result == (asynchronous ? 997 : expected) && completed == expected &&
              overlap == (asynchronous ? 0x4000 : 0) && mounts == unsigned(success) && links == unsigned(success) &&
              fs::exists(package) == (exists || success) &&
              fs::exists(package / "previous-save") == marker_expected &&
              fs::exists(package / kContentInfo) == success &&
              disposition == (success ? (exists ? 2u : 1u) : 0xBADu) &&
              license == (success ? 0u : 0xBADu);
    std::printf("%s flags=%02X exists=%u async=%u result=%u completion=%u expected=%u\n",
                ok ? "PASS" : "FAIL", flags, exists, asynchronous, result, completed, expected);
    ok ? ++passed : ++failed;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    fs::path scratch = fs::canonical(argv[1]);
    if (!fs::is_empty(scratch)) throw std::runtime_error("scratch directory must be empty");
    unsigned index = 0;
    for (uint32_t modifier : {0u, 0x10u}) {
        for (uint32_t disposition = 1; disposition <= 5; ++disposition) {
            for (bool exists : {false, true}) {
                uint32_t expected = disposition == 1 && exists ? 183 :
                    (disposition == 3 || disposition == 5) && !exists ? 3 : 0;
                Case(scratch, ++index, modifier | disposition, exists, expected);
            }
        }
    }
    for (uint32_t flags : {0u, 6u, 0x10u, 0x16u})
        for (bool exists : {false, true}) Case(scratch, ++index, flags, exists, 87);
    Case(scratch, ++index, 0x12, false, 0, true);
    Case(scratch, ++index, 0x13, false, 3, true);
    std::printf("%u passed, %u failed\n", passed, failed);
    return failed ? 1 : 0;
}
