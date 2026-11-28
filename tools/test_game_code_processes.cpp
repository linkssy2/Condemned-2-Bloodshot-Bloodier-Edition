// Exact production Processes class with real Windows child processes and files.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {
namespace fs = std::filesystem;
fs::path compile_log;
struct { std::atomic<bool> cancel{false}; } g_progress;
std::vector<std::string> errors;
unsigned checks = 0;
fs::path CompileLog() { return compile_log; }
void Error(const char* format, ...) {
    char buffer[4096];
    va_list args; va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args); va_end(args);
    errors.emplace_back(buffer);
}
#define LOGE(...) Error(__VA_ARGS__)
#include "game_code_processes.inc"
#undef LOGE

void Check(bool value, const char* message) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
std::wstring Quote(const fs::path& path) { return L"\"" + path.wstring() + L"\""; }
std::string Read(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
bool HasError(const char* fragment) {
    for (const auto& error : errors) if (error.find(fragment) != std::string::npos) return true;
    return false;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--child") {
        DWORD written = 0;
        constexpr char out[] = "compiler stdout marker\n", err[] = "compiler stderr marker\n";
        if (!WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), out, sizeof(out)-1, &written, nullptr)) return 10;
        if (!WriteFile(GetStdHandle(STD_ERROR_HANDLE), err, sizeof(err)-1, &written, nullptr)) return 11;
        std::ofstream marker(fs::path(argv[2]), std::ios::binary); marker << "child ran\n";
        return marker ? 0 : 12;
    }
    Check(argc == 2, "isolated fixture root supplied");
    const fs::path root = fs::absolute(argv[1]);
    Check(!fs::exists(root), "fixture must be a new folder");
    const fs::path self = fs::absolute(argv[0]);
    _wputenv_s(L"C2_DIAGNOSTICS", L"0");
    const fs::path fresh = root / L"Fresh prepare \u2014 \u6D4B\u8BD5";
    fs::create_directories(fresh);
    compile_log = fresh / "logs/compile.log";
    Check(!fs::exists(compile_log.parent_path()), "fresh Unicode installation has no logs directory");
    for (unsigned attempt = 0; attempt != 2; ++attempt) {
        const auto marker = fresh / (L"child-" + std::to_wstring(attempt) + L".txt");
        const auto command = Quote(self) + L" --child " + Quote(marker);
        errors.clear();
        {
            Processes run;
            HANDLE process = run.Start(command, fresh);
            Check(process != nullptr, "production Processes starts a child with diagnostics off and no precreated logs");
            Check(WaitForSingleObject(process, 5000) == WAIT_OBJECT_0, "real child exits within five seconds");
            std::vector<HANDLE> children{process};
            Check(run.WaitAll(children), "production wait accepts completed child");
            Check(Processes::Succeeded(process), "real child exits successfully");
        }
        const auto text = Read(compile_log);
        Check(text.find("compiler stdout marker") != std::string::npos &&
              text.find("compiler stderr marker") != std::string::npos, "stdout and stderr both reach compiler recovery log");
        Check(Read(marker) == "child ran\n" && errors.empty(), "successful child and constructor have no error report");
        Check(std::distance(fs::directory_iterator(compile_log.parent_path()), fs::directory_iterator{}) == 1,
              "preparation creates only its compiler log, without diagnostic logs");
    }

    const fs::path blocked = root / L"Blocked logs \u2014 \u6D4B\u8BD5";
    fs::create_directories(blocked);
    std::ofstream(blocked / "logs", std::ios::binary) << "keep this file";
    compile_log = blocked / "logs/compile.log";
    errors.clear();
    const auto blocked_marker = blocked / "must-not-run.txt";
    {
        Processes run;
        Check(!run.Start(Quote(self) + L" --child " + Quote(blocked_marker), blocked),
              "non-directory log parent safely prevents child startup");
    }
    Check(HasError("compiler log directory"), "blocked parent reports its actual log-directory failure");
    Check(Read(blocked / "logs") == "keep this file" && !fs::exists(blocked_marker),
          "blocked log parent remains untouched and no child runs");

    const fs::path occupied = root / "Occupied log file";
    compile_log = occupied / "logs/compile.log";
    fs::create_directories(compile_log);
    errors.clear();
    const auto occupied_marker = occupied / "must-not-run.txt";
    {
        Processes run;
        Check(!run.Start(Quote(self) + L" --child " + Quote(occupied_marker), occupied),
              "occupied log file safely prevents child startup");
    }
    Check(HasError("compiler log file"), "failed log open reports its actual file failure");
    Check(fs::is_directory(compile_log) && !fs::exists(occupied_marker),
          "occupied log directory remains untouched and no child runs");
    std::printf("PASS: %u real Windows process/log checks; fresh Unicode path, diagnostic-off, retry and failure recovery\n", checks);
}
