#pragma once
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <string>
#include "core/diag.h"

namespace logx {

// Reports require diagnostic opt-in; errors remain available on stderr.
enum class Level { Debug, Info, Warn, Error, Report };

// Opt-in XEX_CAPTURE_DIR uses engine.log; otherwise retain the SDK log naming.
void Init(const std::filesystem::path& dir, const std::string& prefix, bool append = false);
void Write(Level lv, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void Flush();
const std::string& Path();  // UTF-8; empty when no diagnostic file could be opened.

#ifdef NDEBUG
inline constexpr bool kVerbose = false;
#else
inline constexpr bool kVerbose = true;
#endif

inline bool Enabled(Level level) {
    return level == Level::Error || ((kVerbose || level == Level::Report) && diag::Enabled());
}

}  // namespace logx

#define LOG_AT(level, ...) do { if (::logx::Enabled(level)) ::logx::Write(level, __VA_ARGS__); } while (0)
#define LOGD(...) LOG_AT(::logx::Level::Debug, __VA_ARGS__)
#define LOGI(...) LOG_AT(::logx::Level::Info, __VA_ARGS__)
#define LOGW(...) LOG_AT(::logx::Level::Warn, __VA_ARGS__)
#define LOGE(...) LOG_AT(::logx::Level::Error, __VA_ARGS__)
#define LOGR(...) LOG_AT(::logx::Level::Report, __VA_ARGS__)

// logs only the first n times a call site is reached
#define LOG_FIRST(n, ...)                                  \
    do {                                                   \
        if (::logx::Enabled(::logx::Level::Info)) {         \
            static std::atomic<int> _c{0};                 \
            if (_c.fetch_add(1, std::memory_order_relaxed) < (n)) LOGI(__VA_ARGS__); \
        }                                                 \
    } while (0)
