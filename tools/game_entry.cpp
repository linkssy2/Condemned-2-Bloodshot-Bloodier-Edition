#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

namespace {
bool StartGame(const std::wstring& entry, const wchar_t* arguments, DWORD& exitCode, DWORD& error) {
    const auto separator = entry.find_last_of(L"\\/");
    if (separator == std::wstring::npos) {
        error = ERROR_BAD_PATHNAME;
        return false;
    }
    const auto directory = entry.substr(0, separator) + L"\\game";
    const auto executable = directory + L"\\Condemned2.exe";
    // wWinMain supplies the original argument tail, preserving Windows quoting exactly.
    std::wstring command = L"\"" + executable + L"\" " + arguments;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, directory.c_str(), &startup, &process)) {
        error = GetLastError();
        return false;
    }
    CloseHandle(process.hThread);
    const bool completed = WaitForSingleObject(process.hProcess, INFINITE) == WAIT_OBJECT_0;
    const bool ok = completed && GetExitCodeProcess(process.hProcess, &exitCode);
    error = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(process.hProcess);
    return ok;
}

#ifndef C2_GAME_ENTRY_TESTING
int ReportError(DWORD error) {
    wchar_t detail[1024]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, error, 0, detail, 1024, nullptr);
    const auto message = L"Could not run Condemned 2.\n\nKeep this executable beside the game folder.\n\nWindows error " +
        std::to_wstring(error) + L": " + detail;
    MessageBoxW(nullptr, message.c_str(), L"Condemned 2", MB_OK | MB_ICONERROR);
    return 1;
}
#endif
}

#ifndef C2_GAME_ENTRY_TESTING
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    wchar_t entry[32768]{};
    const DWORD length = GetModuleFileNameW(nullptr, entry, 32768);
    if (!length) return ReportError(GetLastError());
    if (length >= 32768) return ReportError(ERROR_INSUFFICIENT_BUFFER);
    DWORD exitCode = 1, error = ERROR_SUCCESS;
    if (!StartGame(std::wstring(entry, length), arguments, exitCode, error)) return ReportError(error);
    return static_cast<int>(exitCode);
}
#endif
