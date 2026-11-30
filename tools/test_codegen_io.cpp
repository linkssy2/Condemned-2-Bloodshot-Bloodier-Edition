#include "codegen_io.h"
#include <cassert>
#include <chrono>
#include <iostream>

namespace fs = std::filesystem;

int main() {
    const auto root = fs::canonical(fs::temp_directory_path()) /
        ("c2-codegen-io-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(root)) throw std::runtime_error("Test directory already exists");
    const auto cleanup = [&] {
        if (fs::canonical(root) != root) throw std::runtime_error("Test directory changed");
        fs::remove_all(root);
    };
    try {
        const auto output = root / "ppc_recomp.18.cpp";
        std::string expected(3 * 1024 * 1024, ' ');
        expected.replace(1448023, 26, "#define PPC_RELOAD r3=ctx.r3");
        expected += '\n';
        codegen_io::WriteIfChanged(output, expected);
        assert(codegen_io::detail::Matches(output, expected));
        const auto timestamp = fs::last_write_time(output) - std::chrono::hours(24);
        fs::last_write_time(output, timestamp);
        codegen_io::WriteIfChanged(output, expected);
        assert(fs::last_write_time(output) == timestamp);

        // A retained hard link proves correction replaces the inode instead of
        // rewriting the corrupted input that another reader may still hold.
        std::string corrupted = expected;
        corrupted[1448028] = '\0';
        { std::ofstream file(output, std::ios::binary); file << corrupted; }
        const auto retained = root / "retained.cpp";
        fs::create_hard_link(output, retained);
        codegen_io::WriteIfChanged(output, expected);
        assert(codegen_io::detail::Matches(output, expected));
        assert(codegen_io::detail::Matches(retained, corrupted));
        assert(!fs::equivalent(output, retained));

        codegen_io::WriteIfChanged(root / "empty.h", "");
        assert(fs::file_size(root / "empty.h") == 0);
        bool failed = false;
        try { codegen_io::WriteIfChanged(output, corrupted); }
        catch (const std::exception&) { failed = true; }
        assert(failed && codegen_io::detail::Matches(output, expected));

        const auto blocked = root / "blocked.cpp";
        fs::create_directory(blocked);
        { std::ofstream keep(blocked / "keep"); keep << "preserve"; }
        failed = false;
        try { codegen_io::WriteIfChanged(blocked, expected); }
        catch (const std::exception&) { failed = true; }
        assert(failed && codegen_io::detail::Matches(blocked / "keep", "preserve"));
        failed = false;
        try { codegen_io::WriteIfChanged(root / "missing/output.cpp", expected); }
        catch (const std::exception&) { failed = true; }
        assert(failed);
        for (const auto& entry : fs::directory_iterator(root))
            assert(entry.path().filename().string().find(".generated-") == std::string::npos);
        cleanup();
        std::cout << "PASS: unchanged timestamps, exact large output, fresh-inode NUL recovery, empty output, rejected NUL input and I/O failure preservation\n";
    } catch (...) {
        cleanup();
        throw;
    }
}
