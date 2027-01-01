#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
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

constexpr wchar_t childArgs[] = LR"(--child  "plain" "two words" "" "C:\trailing\\" "a\"b" )" L"\u65e5\u672c\u8a9e";

struct ErrorDialog {
    DWORD pid;
    bool closed = false;
};

BOOL CALLBACK CloseError(HWND window, LPARAM context) {
    auto& dialog = *reinterpret_cast<ErrorDialog*>(context);
    DWORD owner = 0;
    GetWindowThreadProcessId(window, &owner);
    wchar_t title[64]{};
    if (owner == dialog.pid && IsWindowVisible(window) && GetWindowTextW(window, title, 64) &&
        std::wstring(title) == L"Condemned 2")
        dialog.closed = PostMessageW(window, WM_CLOSE, 0, 0) != FALSE;
    return TRUE;
}

void CheckLaunch(const fs::path& entry, const wchar_t* arguments, DWORD expected, HDESK errors = nullptr) {
    std::wstring command = L"\"" + entry.wstring() + L"\"";
    if (*arguments) command.append(L" ").append(arguments);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    wchar_t desktop[128]{};
    if (errors) {
        Check(GetUserObjectInformationW(errors, UOI_NAME, desktop, sizeof(desktop), nullptr) != FALSE,
              "private error desktop name available");
        startup.lpDesktop = desktop;
    }
    PROCESS_INFORMATION process{};
    Check(CreateProcessW(entry.c_str(), command.data(), nullptr, nullptr, FALSE,
                         CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process) != FALSE,
          "built GUI starter launches from an unrelated working directory");
    CloseHandle(process.hThread);
    ErrorDialog dialog{process.dwProcessId};
    if (errors) {
        for (int i = 0; i < 100 && WaitForSingleObject(process.hProcess, 50) == WAIT_TIMEOUT; ++i)
            EnumDesktopWindows(errors, CloseError, reinterpret_cast<LPARAM>(&dialog));
    }
    const DWORD wait = WaitForSingleObject(process.hProcess, 10000);
    if (wait != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 99);
    Check(wait == WAIT_OBJECT_0, "starter waits for child and exits promptly");
    DWORD exitCode = 0;
    Check(GetExitCodeProcess(process.hProcess, &exitCode) != FALSE, "starter exit code readable");
    CloseHandle(process.hProcess);
    Check(exitCode == expected, "arguments, game working directory, no console and child exit code preserved");
    if (errors)
        Check(dialog.closed, "broken installation shows the Condemned 2 error dialog");
    else
        Check(fs::remove(entry.parent_path() / "game" / "child-result.txt"), "child wrote in the game directory");
}
}

int wmain(int argc, wchar_t** argv) {
    if (fs::path(argv[0]).filename() == L"Condemned2.exe") {
        if (argc != 1 && (argc != 8 || std::wstring(argv[1]) != L"--child" ||
            std::wstring(argv[2]) != L"plain" || std::wstring(argv[3]) != L"two words" ||
            std::wstring(argv[4]) != L"" || std::wstring(argv[5]) != L"C:\\trailing\\" ||
            std::wstring(argv[6]) != L"a\"b" || std::wstring(argv[7]) != L"\u65e5\u672c\u8a9e")) return 90;
        if (fs::current_path() != fs::path(argv[0]).parent_path()) return 91;
        if (GetConsoleWindow() != nullptr) return 92;
        if (argc > 1 && !std::wstring(GetCommandLineW()).ends_with(childArgs)) return 93;
        std::ofstream("child-result.txt") << "arguments and working directory verified\n";
        return argc == 1 ? 0 : 37;
    }
    Check(argc == 3, "fresh fixture directory and built starter supplied");
    const auto root = fs::absolute(argv[1]);
    Check(fs::create_directories(root), "fixture directory is fresh");
    fs::create_directory(root / "game");
    const auto runtime = root / "game" / "Condemned2.exe";
    fs::copy_file(fs::absolute(argv[0]), runtime);
    const auto entry = root / "Condemned2.exe";
    fs::copy_file(fs::absolute(argv[2]), entry);
    CheckLaunch(entry, L"", 0);
    CheckLaunch(entry, childArgs, 37);
    fs::remove(runtime);
    auto name = L"C2EntryTest_" + std::to_wstring(GetCurrentProcessId());
    HDESK errors = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    Check(errors != nullptr, "private desktop for missing file and directory errors");
    CheckLaunch(entry, L"", 1, errors);
    fs::remove(root / "game");
    CheckLaunch(entry, L"", 1, errors);
    CloseDesktop(errors);
    fs::remove(entry);
    fs::remove(root);
    std::printf("PASS: %u direct game entry checks\n", checks);
}
