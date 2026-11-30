#pragma once

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace codegen_io {
namespace detail {
inline bool Matches(const std::filesystem::path& path, std::string_view expected) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    char block[65536];
    for (size_t offset = 0; offset < expected.size();) {
        const size_t count = std::min(sizeof(block), expected.size() - offset);
        input.read(block, static_cast<std::streamsize>(count));
        if (input.gcount() != static_cast<std::streamsize>(count) ||
            std::memcmp(block, expected.data() + offset, count)) return false;
        offset += count;
    }
    return input.peek() == std::char_traits<char>::eof() && input.eof() && !input.bad();
}

inline std::system_error IoError(const char* operation, const std::filesystem::path& path) {
    const int error = errno;
    return std::system_error(error, std::generic_category(), std::string(operation) + ": " + path.string());
}

inline void WriteFresh(const std::filesystem::path& path, std::string_view text, bool& owned) {
#ifdef _WIN32
    int file = _wopen(path.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
#else
    int file = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
#endif
    if (file < 0) throw IoError("Cannot create generated output", path);
    owned = true;
    try {
        for (size_t offset = 0; offset < text.size();) {
            const auto count = static_cast<unsigned>(std::min<size_t>(65536, text.size() - offset));
#ifdef _WIN32
            const auto written = _write(file, text.data() + offset, count);
#else
            const auto written = write(file, text.data() + offset, count);
#endif
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) {
                if (!written) errno = EIO;
                throw IoError("Cannot write generated output", path);
            }
            offset += static_cast<size_t>(written);
        }
#ifdef _WIN32
        if (_commit(file)) throw IoError("Cannot flush generated output", path);
        const int closed = _close(file);
#else
        if (fsync(file)) throw IoError("Cannot flush generated output", path);
        const int closed = close(file);
#endif
        file = -1;
        if (closed) throw IoError("Cannot close generated output", path);
    } catch (...) {
        if (file >= 0) {
#ifdef _WIN32
            _close(file);
#else
            close(file);
#endif
        }
        throw;
    }
}

inline void Replace(const std::filesystem::path& source, const std::filesystem::path& target) {
#ifdef _WIN32
    if (!MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::system_error(GetLastError(), std::system_category(), "Cannot replace generated output: " + target.string());
#else
    std::filesystem::rename(source, target);
#endif
}
}  // namespace detail

inline void WriteIfChanged(const std::filesystem::path& path, std::string_view text) {
    if (text.find('\0') != std::string_view::npos)
        throw std::runtime_error("Generated text contains a NUL: " + path.string());
    // Preserve timestamps for valid unchanged output; mismatched cached reads
    // must be replaced through a fresh inode, never repaired by guessing bytes.
    if (detail::Matches(path, text)) return;
    static std::atomic<uint64_t> sequence = 0;
    std::exception_ptr failure;
    for (int attempt = 0; attempt < 2; ++attempt) {
        auto temporary = path;
        temporary += ".generated-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                     "-" + std::to_string(sequence.fetch_add(1)) + ".tmp";
        bool owned = false;
        try {
            detail::WriteFresh(temporary, text, owned);
            if (!detail::Matches(temporary, text))
                throw std::runtime_error("Generated output readback differs: " + temporary.string());
            detail::Replace(temporary, path);
            owned = false;
            if (!detail::Matches(path, text))
                throw std::runtime_error("Published generated output readback differs: " + path.string());
            return;
        } catch (...) {
            failure = std::current_exception();
            if (owned) {
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
            }
        }
    }
    std::rethrow_exception(failure);
}
}  // namespace codegen_io
