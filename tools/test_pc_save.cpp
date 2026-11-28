// Production filesystem selection; all fixtures remain inside this workspace.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include "app/app.h"
#include "core/log.h"

namespace {
namespace fs = std::filesystem;
unsigned checks;
int instance = 0;
fs::path exe_dir, fail_directory;
void Check(bool value, const char* message) {
    ++checks;
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
HANDLE TestCreateFile(const wchar_t* path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
                      DWORD creation, DWORD flags, HANDLE template_file) {
    if (!fail_directory.empty() && fs::path(path) == fail_directory) {
        SetLastError(ERROR_ACCESS_DENIED); return INVALID_HANDLE_VALUE;
    }
    return CreateFileW(path, access, share, security, creation, flags, template_file);
}
std::string Read(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}
void Write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary); output << text; output.close();
    Check(bool(output), "fixture write completed");
}
}
namespace app {
std::recursive_mutex& UiLock() { static std::recursive_mutex mutex; return mutex; }
int Instance() { return instance; }
fs::path ExeDir() { return exe_dir; }
}
namespace logx { void Write(Level, const char*, ...) {} }
#define CreateFileW TestCreateFile
#include "../src/common/pc_save.cpp"
#undef CreateFileW

int main(int argc, char** argv) {
    using namespace condemned2;
    const auto root = fs::absolute("evidence") / ("pc-save-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    Check(fs::create_directory(root), "test directory fresh");
    exe_dir = root / "game"; fs::create_directory(exe_dir);
    fs::path selected; std::string error;
    const auto portable = exe_dir / "hdd";
    Check(SelectPcSaveDirectory(portable, selected, error) && error.empty() && selected == portable,
          "new player selects only game-folder portable storage");
    auto ui = GetPcSaveInfo();
    Check(ui.portable && ui.data_folder == portable && ui.save_folder == portable / "hdd" / "Content" &&
          ui.backup_folder.empty() && ui.status == "Portable saves stay with this game folder.",
          "UI reports portable data/content paths without migration or backup");
    const auto save = ui.save_folder / "fixture.sav";
    Write(save, "new checkpoint");
    Check(SelectPcSaveDirectory(portable, selected, error) && Read(save) == "new checkpoint",
          "relaunch preserves existing checkpoint bytes");
    fail_directory = portable;
    selected = "not-selected";
    Check(!SelectPcSaveDirectory(portable, selected, error) && selected == "not-selected" &&
          error.find("No alternate save location was used") != std::string::npos && Read(save) == "new checkpoint",
          "unwritable data root stops boot without fallback or progress changes");
    fail_directory = portable / "hdd" / "Content";
    Check(!SelectPcSaveDirectory(portable, selected, error), "unwritable content folder stops boot");
    fail_directory.clear();
    Check(SelectPcSaveDirectory(portable, selected, error) && error.empty() && Read(save) == "new checkpoint",
          "restoring folder access resumes the same progress");
    const auto outside = root / "outside";
    Check(!SelectPcSaveDirectory(outside, selected, error) && !fs::exists(outside),
          "outside path rejected before creating or writing it");
    instance = 2;
    Check(SelectPcSaveDirectory(exe_dir / "hdd2", selected, error) && selected == exe_dir / "hdd2" && Read(save) == "new checkpoint",
          "second runtime instance isolated inside the game folder");
    Check(!SelectPcSaveDirectory(portable, selected, error), "second instance cannot select first instance saves");
    instance = 3;
    Write(exe_dir / "hdd3", "not a directory");
    Check(!SelectPcSaveDirectory(exe_dir / "hdd3", selected, error) && Read(exe_dir / "hdd3") == "not a directory",
          "blocked storage fails clearly and leaves the conflicting file untouched");
    instance = 0;
    if (argc == 2) {
        const fs::path original = fs::absolute(argv[1]);
        exe_dir = root / "real-game"; fs::create_directory(exe_dir);
        std::vector<fs::path> files;
        for (const auto& entry : fs::recursive_directory_iterator(original)) if (entry.is_regular_file()) {
            const auto relative = entry.path().lexically_relative(original);
            const auto dest = exe_dir / "hdd" / relative;
            fs::create_directories(dest.parent_path());
            fs::copy_file(entry.path(), dest, fs::copy_options::none);
            files.push_back(relative);
        }
        Check(files.size() == 4, "four actual checkpoint/settings files provided");
        Check(SelectPcSaveDirectory(exe_dir / "hdd", selected, error) && selected == exe_dir / "hdd",
              "actual saved-game tree retained as portable storage");
        for (const auto& relative : files)
            Check(Read(original / relative) == Read(selected / relative), "actual save file remains byte-identical");
        Check(!fs::exists(selected / ".xexrecomp-save-root") && !fs::exists(exe_dir / "backups"),
              "selector creates no migration markers or extra copies");
    }
    std::printf("PASS: %u portable PC-save checks; production filesystem selector; fixtures at %s\n", checks, root.string().c_str());
}
