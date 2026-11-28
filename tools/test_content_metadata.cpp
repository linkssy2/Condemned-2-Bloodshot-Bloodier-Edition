// Exercise the production package reader with Windows and Linux metadata bytes.
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include "../sdk/runtime/xam/content.cpp"

namespace kernel {
void RegisterExport(Library, uint32_t, ExportFn) {}
const xex::Image& LoadedImage() { static const xex::Image image{}; return image; }
void MountFolder(const std::string&, const std::string&) { std::abort(); }
}
namespace logx { void Write(Level, const char*, ...) { std::abort(); } }

int main() {
    const auto root = fs::temp_directory_path() /
        ("c2-content-metadata-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(root)) return 2;
    unsigned checks = 0;
    const auto check = [&](bool value, const char* label) {
        ++checks;
        if (!value) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
    };
    for (const char* newline : {"\n", "\r\n"}) {
        std::ofstream file(root / ".content", std::ios::binary);
        file << "User Settings" << newline << "Profile.ltp" << newline;
        file.close();
        check(bool(file), "metadata fixture written");
        const auto record = kernel::ReadPackage(root);
        check(record.display == "User Settings", "display name independent of host newline format");
        check(record.file == "Profile.ltp", "exact package identity independent of host newline format");
    }
    fs::remove(root / ".content");
    std::ofstream legacy(root.string() + ".name", std::ios::binary);
    legacy << "Old save\r\n"; legacy.close();
    const auto record = kernel::ReadPackage(root);
    check(record.display == "Old save", "legacy Windows display name normalized");
    check(record.file == root.filename().string(), "legacy filename fallback retained");
    fs::remove(root.string() + ".name"); fs::remove(root);
    std::printf("PASS: %u production content-metadata checks\n", checks);
}
