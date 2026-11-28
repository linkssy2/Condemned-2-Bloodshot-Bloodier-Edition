#pragma once
#ifndef _WIN32
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace posix_file {
struct File {
    int fd = -1;
    explicit File(int value) : fd(value) {
        if (fd < 0) throw std::runtime_error(std::strerror(errno));
    }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    ~File() { if (fd >= 0) ::close(fd); }
};
inline void Check(bool ok) { if (!ok) throw std::runtime_error(std::strerror(errno)); }
inline void SyncDirectory(const std::filesystem::path& path) {
    File dir(::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    Check(::fsync(dir.fd) == 0);
}
inline std::vector<uint8_t> Read(int fd, uint64_t maximum) {
    struct stat before{}, after{};
    Check(::fstat(fd, &before) == 0);
    if (!S_ISREG(before.st_mode) || before.st_size <= 0 || uint64_t(before.st_size) > maximum)
        throw std::runtime_error("The file is empty, too large, or not a regular file.");
    std::vector<uint8_t> bytes(size_t(before.st_size));
    size_t done = 0;
    while (done < bytes.size()) {
        const auto n = ::pread(fd, bytes.data() + done, bytes.size() - done, off_t(done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) throw std::runtime_error("Could not read the complete file.");
        done += size_t(n);
    }
    Check(::fstat(fd, &after) == 0);
    if (before.st_size != after.st_size || before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
        before.st_mtim.tv_nsec != after.st_mtim.tv_nsec || before.st_ctim.tv_sec != after.st_ctim.tv_sec ||
        before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
        throw std::runtime_error("The file changed while it was read.");
    return bytes;
}
inline std::vector<uint8_t> Read(const std::filesystem::path& path, uint64_t maximum) {
    File file(::open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    Check(::flock(file.fd, LOCK_SH | LOCK_NB) == 0);
    return Read(file.fd, maximum);
}
inline void WriteNew(const std::filesystem::path& path, const void* bytes, size_t size) {
    File file(::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    Check(::flock(file.fd, LOCK_EX | LOCK_NB) == 0);
    size_t done = 0;
    while (done < size) {
        const auto n = ::write(file.fd, static_cast<const char*>(bytes) + done, size - done);
        if (n < 0 && errno == EINTR) continue;
        Check(n > 0);
        done += size_t(n);
    }
    Check(::fsync(file.fd) == 0);
}
} // namespace posix_file
#endif
