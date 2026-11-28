#define C2_GAME_ENTRY_TESTING
#include "game_entry.cpp"
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>

namespace fs = std::filesystem;
namespace {
unsigned checks = 0;
void Check(bool condition, const char* description) {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc > 1 && std::wstring(argv[1]) == L"--child") {
        if (argc != 8 || std::wstring(argv[2]) != L"plain" ||
            std::wstring(argv[3]) != L"two words" || std::wstring(argv[4]) != L"" ||
            std::wstring(argv[5]) != L"C:\\trailing\\" || std::wstring(argv[6]) != L"a\"b" ||
            std::wstring(argv[7]) != L"\u65e5\u672c\u8a9e") return 90;
        if (fs::current_path() != fs::path(argv[0]).parent_path()) return 91;
        if (GetConsoleWindow() != nullptr) return 92;
        std::ofstream("child-result.txt") << "arguments and working directory verified\n";
        return 37;
    }
    Check(argc == 3, "fresh fixture directory and built starter supplied");
    const auto root = fs::absolute(argv[1]);
    Check(!fs::exists(root), "fixture directory is fresh");
    fs::create_directories(root / "game");
    const auto runtime = root / "game" / "Condemned2.exe";
    fs::copy_file(fs::absolute(argv[0]), runtime);
    const auto entry = root / "Condemned2.exe";
    fs::copy_file(fs::absolute(argv[2]), entry);
    const auto arguments = LR"(--child plain "two words" "" "C:\trailing\\" "a\"b" )" L"\u65e5\u672c\u8a9e";
    std::wstring command = L"\"" + entry.wstring() + L"\" " + arguments;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    Check(CreateProcessW(entry.c_str(), command.data(), nullptr, nullptr, FALSE,
                         CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE,
          "built GUI starter launches from an unrelated working directory");
    CloseHandle(process.hThread);
    const DWORD wait = WaitForSingleObject(process.hProcess, 10000);
    if (wait != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 99);
    Check(wait == WAIT_OBJECT_0, "starter waits for child and exits promptly");
    DWORD exitCode = 0;
    Check(GetExitCodeProcess(process.hProcess, &exitCode) != FALSE, "starter exit code readable");
    CloseHandle(process.hProcess);
    Check(exitCode == 37, "exact arguments, Unicode, game working directory, no console and child exit code preserved");
    Check(fs::exists(root / "game" / "child-result.txt"), "child writes only inside the game directory");
    fs::remove(runtime);
    DWORD error = 0;
    Check(!StartGame(entry.wstring(), L"", exitCode, error) && error == ERROR_FILE_NOT_FOUND,
          "missing game executable returns the Windows error");
    Check(!StartGame(L"Condemned2.exe", L"", exitCode, error) && error == ERROR_BAD_PATHNAME,
          "invalid entry path fails without launching a child");
    std::printf("PASS: %u direct game entry checks\n", checks);
}
