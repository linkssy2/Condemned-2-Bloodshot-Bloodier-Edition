#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <linux/fs.h>
#include <sys/syscall.h>
#include "core/posix_file.h"
#endif
#include <stdexcept>

#include "app/app.h"
#include "core/log.h"
#include "pc_save.h"

namespace condemned2 {
namespace {
namespace fs = std::filesystem;
PcSaveInfo info;

std::string Text(const fs::path& path) {
    const auto utf8 = path.u8string();
    return {reinterpret_cast<const char*>(utf8.data()), utf8.size()};
}
void WritableDirectory(const fs::path& path) {
    fs::create_directories(path);
#ifdef _WIN32
    HANDLE handle = CreateFileW(path.c_str(), FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot write portable save folder " + Text(path) +
            " (Windows error " + std::to_string(GetLastError()) + ").");
    CloseHandle(handle);
#else
    posix_file::File dir(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const auto name = ".write-check-" + std::to_string(getpid());
    posix_file::File probe(::openat(dir.fd, name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    const auto published = name + ".published";
    bool renamed = false;
    try {
        posix_file::Check(::fsync(probe.fd) == 0);
        if (::syscall(SYS_renameat2, dir.fd, name.c_str(), dir.fd, published.c_str(), RENAME_NOREPLACE) != 0) {
            if (errno == EINVAL || errno == ENOSYS || errno == EOPNOTSUPP)
                throw std::runtime_error("This filesystem does not support atomic save updates. Move the entire game folder to a native Linux filesystem such as ext4.");
            posix_file::Check(false);
        }
        renamed = true;
        posix_file::Check(::unlinkat(dir.fd, published.c_str(), 0) == 0);
        posix_file::Check(::fsync(dir.fd) == 0);
    } catch (...) {
        ::unlinkat(dir.fd, (renamed ? published : name).c_str(), 0);
        throw;
    }
#endif
}
}

// The runtime supplies ExeDir/hdd (hddN for another instance). No migration or
// alternate storage: inaccessible saves stop boot instead of reopening older data.
bool SelectPcSaveDirectory(const fs::path& portable, fs::path& selected, std::string& error) {
    error.clear();
    try {
        const fs::path game = fs::canonical(app::RuntimeDir());
        const fs::path expected = game / (app::Instance() > 1 ? L"hdd" + std::to_wstring(app::Instance()) : L"hdd");
        const fs::path target = fs::weakly_canonical(portable);
        const fs::path content = target / L"hdd" / L"Content";
        if (target != expected || fs::weakly_canonical(content) != content)
            throw std::runtime_error("Portable saves must remain inside the game folder; an outside path or folder redirect was rejected.");
        // The SDK's DataDir accepts native narrow paths. Fail before guest boot
        // if conversion would select a different directory.
        if (fs::path(target.string()) != target)
            throw std::runtime_error("This game-folder path cannot be represented by the runtime.");
        WritableDirectory(target);
        WritableDirectory(content);
        PcSaveInfo chosen{target, content, {}, "Portable saves stay with this game folder.", true};
        selected = target;
        LOGR("PC saves: %s", chosen.status.c_str());
        LOGR("PC saves: data=%s content=%s", Text(target).c_str(), Text(content).c_str());
        std::lock_guard lock(app::UiLock());
        info = std::move(chosen);
        return true;
    } catch (const std::exception& failure) {
        error = std::string(failure.what()) + " No alternate save location was used. Restore access to the game folder and try again.";
        LOGE("PC saves: %s", error.c_str());
        std::lock_guard lock(app::UiLock());
        info = {};
        info.status = error;
        return false;
    }
}
PcSaveInfo GetPcSaveInfo() {
    std::lock_guard lock(app::UiLock());
    return info;
}
}
