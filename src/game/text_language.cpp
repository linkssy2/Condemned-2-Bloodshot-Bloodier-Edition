#include "text_language.h"
#include "native_gfx.h"
#include "app/app.h"
#include <array>
#include <atomic>
#include <cstring>

PPC_EXTERN_FUNC(__imp__sub_826B3BF8);
PPC_EXTERN_FUNC(__imp__sub_826F9858);

namespace condemned2 {
namespace {
constexpr uint32_t kApi = 0x82966DB0, kDatabase = 0x82966DB4, kPath = 0x82966DBC;
constexpr uint32_t kApiTable = 0x82087A78, kFiles = 0x829644F8;
constexpr std::array languages{app::kEnglish, app::kSpanish, app::kFrench, app::kItalian};
constexpr std::array<uint32_t, languages.size()> paths{0x8206C784, 0x8206C718, 0x8206C760, 0x8206C73C};
constexpr std::array names{"database_string\\English\\Yeti.strdb", "database_string\\Spanish\\Yeti.strdb",
                           "database_string\\French\\Yeti.strdb", "database_string\\Italian\\Yeti.strdb"};
struct LanguageCache { uint32_t api = 0; std::array<uint32_t, languages.size()> databases{}; } cache;
std::atomic<uint32_t> active_language{0};
bool refresh_pending = false;

bool Range(uint32_t at, uint32_t bytes) {
    if (!kernel::g_base || !at || !bytes || at > UINT32_MAX - bytes) return false;
    for (uint64_t p = at; p < uint64_t(at) + bytes; p = (p & ~uint64_t(4095)) + 4096)
        if (!mem::IsCommitted(uint32_t(p))) return false;
    return mem::IsCommitted(at + bytes - 1);
}
int Index(uint32_t language) {
    for (unsigned i = 0; i < languages.size(); ++i) if (languages[i] == language) return int(i);
    return -1;
}
uint32_t Method(uint32_t object, uint32_t offset) {
    if (!Range(object, 4)) return 0;
    const uint32_t table = kernel::R32(object);
    if (!Range(table, offset + 4)) return 0;
    const uint32_t function = kernel::R32(table + offset);
    return function >= 0x82110000 && function < 0x828D0000 && Range(function, 4) ? function : 0;
}
bool Database(uint32_t database, uint32_t api) {
    return Range(database, 36) && kernel::R32(database) == api && kernel::R32(database + 24) != 0;
}
uint32_t Load(gfx::Movie& movie, uint32_t api, unsigned index) {
    if (!Range(paths[index], uint32_t(std::strlen(names[index]) + 1)) ||
        std::strcmp(reinterpret_cast<const char*>(kernel::HostPtr(paths[index])), names[index]) != 0 || !Range(kFiles, 4)) return 0;
    const uint32_t engine = kernel::R32(kFiles), get_files = Method(engine, 36);
    if (!get_files) return 0;
    const uint32_t files = uint32_t(movie.Native(get_files, {engine})), open = Method(files, 8);
    if (!open) return 0;
    const uint32_t stream = uint32_t(movie.Native(open, {files, paths[index]})), close = Method(stream, 0);
    if (!close) return 0;
    // Same parser as 826B3D30, without its early destruction of the active database.
    const uint32_t result = uint32_t(movie.Native(0x8281D950, {api, stream}));
    movie.Native(close, {stream});
    if (!result) return 0;
    std::string back, options;
    if (Database(result, api) && movie.LocalizeFromDatabase(api, result, "IDS_BACK", back) &&
        movie.LocalizeFromDatabase(api, result, "IDS_OPTIONS", options) && back != options &&
        back != "IDS_BACK" && options != "IDS_OPTIONS") return result;
    if (Range(result, 36) && kernel::R32(result) == api) movie.Native(0x8281CB08, {api, result});
    return 0;
}
}

uint32_t NativeTextLanguage() {
    const uint32_t language = active_language.load(std::memory_order_acquire);
    return language ? language : app::BootLanguage();
}

bool ApplyNativeTextLanguage(gfx::Movie& movie, uint32_t language, std::string& error) {
    error.clear();
    const int wanted = Index(language), current = Index(NativeTextLanguage());
    if (wanted < 0 || current < 0) { error = "Unsupported text language."; return false; }
    if (wanted == current) {
        if (refresh_pending) refresh_pending = !RefreshNativeLocalizedText(movie, error);
        return !refresh_pending;
    }
    error = "The game's text database is unavailable. Reopen Options and try again.";
    if (!movie || !Range(kApi, 16)) return false;
    const uint32_t api = kernel::R32(kApi), previous = kernel::R32(kDatabase), previous_path = kernel::R32(kPath);
    if (!Range(api, 4) || kernel::R32(api) != kApiTable || !Database(previous, api) ||
        Method(api, 4) != 0x8281D950 || Method(api, 8) != 0x8281CB08) return false;
    if (!cache.api) { cache.api = api; cache.databases[current] = previous; }
    if (cache.api != api || cache.databases[current] != previous) return false;
    if (!cache.databases[wanted]) cache.databases[wanted] = Load(movie, api, unsigned(wanted));
    const uint32_t candidate = cache.databases[wanted];
    if (!candidate) { error = "The selected language files could not be loaded. Previous language was kept."; return false; }
    if (!Database(candidate, api) || kernel::R32(kApi) != api || kernel::R32(kDatabase) != previous) return false;
    // Loaded tables stay alive: existing subtitle/gameplay char pointers may refer to previous tables.
    kernel::W32(kDatabase, candidate); kernel::W32(kPath, paths[wanted]);
    if (!RefreshNativeLocalizedText(movie, error)) {
        kernel::W32(kDatabase, previous); kernel::W32(kPath, previous_path);
        std::string rollback_error;
        refresh_pending = !RefreshNativeLocalizedText(movie, rollback_error);
        if (refresh_pending) error += " Previous text refresh failed: " + rollback_error;
        return false;
    }
    active_language.store(language, std::memory_order_release);
    refresh_pending = false;
    error.clear(); return true;
}

void ReleaseInactiveTextDatabase(PPCContext& ctx) {
    if (!cache.api || uint32_t(ctx.r[3]) != 0x82966DC0 || !Range(uint32_t(ctx.r[3]), 4) || kernel::R32(uint32_t(ctx.r[3])) != 1 ||
        !Range(kApi, 16) || kernel::R32(kApi) != cache.api) return;
    const uint32_t current = kernel::R32(kDatabase);
    for (uint32_t database : cache.databases) if (database && database != current && Database(database, cache.api)) {
        PPCContext cleanup = ctx;
        kernel::CallGuest(cleanup, 0x8281CB08, {cache.api, database});
    }
    cache = {}; refresh_pending = false;
}
}

PPC_FUNC(sub_826B3BF8) {
    condemned2::ReleaseInactiveTextDatabase(ctx);
    __imp__sub_826B3BF8(ctx, base);
}

PPC_FUNC(sub_826F9858) {
    // Resource-owner reinitialization must use the choice made in this session.
    const int index = condemned2::Index(condemned2::NativeTextLanguage());
    if (index >= 0) ctx.r[3] = condemned2::paths[index];
    else __imp__sub_826F9858(ctx, base);
}
