#pragma once
#include <cstdlib>
#include <filesystem>

// The launcher opts a single process into diagnostics. Direct launches stay quiet.
namespace diag {

inline bool Enabled() {
    static const bool on = [] {
        const char* value = std::getenv("C2_DIAGNOSTICS");
        return value && value[0] == '1' && value[1] == '\0';
    }();
    return on;
}

// Secondary trace switches never bypass the master opt-in. Callers cache them.
inline bool Requested(const char* name) {
    if (!Enabled()) return false;
    const char* value = std::getenv(name);
    return value && *value && *value != '0';
}

// F3, the switches below and a title's own debug features
#ifdef NDEBUG
inline constexpr bool kDebug = false;
#else
inline constexpr bool kDebug = true;
#endif

// XEX_PERF set: perf log lines once a second and the read-backs named
inline bool Perf() {
    static const bool on = kDebug && Requested("XEX_PERF");
    return on;
}

// XEX_CAPTURE_DIR: where F3 saves a frame, empty: a captures folder beside the exe
inline const std::filesystem::path& CaptureDir() {
    static const std::filesystem::path dir = [] {
        if (!Enabled()) return std::filesystem::path();
#ifdef _WIN32
        const wchar_t* v = _wgetenv(L"XEX_CAPTURE_DIR");
#else
        const char* v = std::getenv("XEX_CAPTURE_DIR");
#endif
        return v ? std::filesystem::path(v) : std::filesystem::path();
    }();
    return dir;
}

}  // namespace diag
