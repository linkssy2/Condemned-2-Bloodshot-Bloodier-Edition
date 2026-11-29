#include "text_language.h"
#include "native_gfx.h"
#include <atomic>
#include <unordered_map>
#include <unordered_set>

namespace condemned2 {
namespace {
constexpr uint32_t kSprite = 0x8200DCC8, kTextField = 0x8200F798;
constexpr uint32_t kDatabaseHandle = 0x82966DB4, kRebuildText = 0x82270E08;
constexpr size_t kMaxCharacters = 8192;
struct MovieTextState { uint32_t view, root, database; bool operator==(const MovieTextState&) const = default; };
thread_local std::unordered_map<uint32_t, MovieTextState> refreshed_movies;
std::atomic<bool> text_refresh_started{false};

bool ReadableTextRange(uint32_t at, uint32_t bytes) {
    if (!kernel::g_base || !at || !bytes || at > UINT32_MAX - bytes) return false;
    for (uint64_t p = at; p < uint64_t(at) + bytes; p = (p & ~uint64_t(4095)) + 4096)
        if (!mem::IsCommitted(uint32_t(p))) return false;
    return mem::IsCommitted(at + bytes - 1);
}

bool TextMovieState(gfx::Movie& movie, MovieTextState& state) {
    if (!movie || !ReadableTextRange(movie.Object(), 8) || !ReadableTextRange(kDatabaseHandle, 4)) return false;
    state.view = kernel::R32(movie.Object() + 4);
    if (!ReadableTextRange(state.view, 40)) return false;
    state.root = kernel::R32(state.view + 36);
    state.database = kernel::R32(kDatabaseHandle);
    return state.database && ReadableTextRange(state.root, 164) && kernel::R32(state.root) == kSprite;
}

bool LocalizedTextSource(uint32_t field, bool& localized) {
    // Exact TU small-string representation consumed by 82270E08 at 82270F8C.
    const uint32_t source = field + 0x104;
    const int8_t tag = int8_t(kernel::R8(source));
    const uint32_t text = tag >= 0 ? source + 1 : tag == -1 ? kernel::R32(source + 12) :
        tag == -2 ? kernel::R32(source + 4) : 0;
    if (!text || !ReadableTextRange(text, 1)) return false;
    localized = kernel::R8(text) == '#';
    if (!localized) return true;
    // Keys are bounded independently of the translated result's length. Inline
    // storage is only 15 bytes; heap/static forms may hold longer authored IDs.
    const unsigned limit = tag >= 0 ? 15 : 4096;
    for (unsigned i = 1; i < limit; ++i) {
        if (text > UINT32_MAX - i || !ReadableTextRange(text + i, 1)) return false;
        if (!kernel::R8(text + i)) return true;
    }
    return false;
}

bool RebuildMovieText(gfx::Movie& movie, const MovieTextState& state, std::string& error) {
    struct Node { uint32_t character, depth; };
    std::vector<Node> pending{{state.root, 0}};
    std::vector<uint32_t> fields;
    std::unordered_set<uint32_t> seen;
    error = "The menu text could not be refreshed. Reopen Options and try again.";
    // Preflight the complete live tree before rebuilding any field. In this TU
    // each sprite owns an 8-byte display-list array: child pointer at entry+4.
    // Proven by 82250A90/8229F340; constructor 82259990 sets kSprite.
    while (!pending.empty()) {
        const Node node = pending.back(); pending.pop_back();
        if (node.depth > 128 || seen.size() >= kMaxCharacters || !seen.insert(node.character).second ||
            !ReadableTextRange(node.character, 76)) return false;
        const uint32_t type = kernel::R32(node.character);
        if (type == kTextField) {
            if (!ReadableTextRange(node.character, 348)) return false;
            bool localized = false;
            if (!LocalizedTextSource(node.character, localized)) return false;
            if (localized && kernel::R8(node.character + 0x150) != 1) {
                const uint32_t format = kernel::R32(node.character + 0x90);
                if (!ReadableTextRange(format, 128)) return false;
                const uint32_t font = kernel::R32(format + 0x48);
                if (font && !ReadableTextRange(font, 92)) return false;
                fields.push_back(node.character);
            }
        } else if (type == kSprite) {
            if (!ReadableTextRange(node.character, 164)) return false;
            const uint32_t count = kernel::R32(node.character + 160), entries = kernel::R32(node.character + 156);
            if (count > kMaxCharacters || pending.size() + seen.size() + count > kMaxCharacters ||
                (count && !ReadableTextRange(entries, count * 8))) return false;
            for (uint32_t i = 0; i < count; ++i)
                pending.push_back({kernel::R32(entries + i * 8 + 4), node.depth + 1});
        }
    }
    if (!ReadableTextRange(kRebuildText, 4) || !movie.NativeStackAvailable(0x4000)) return false;
    // 82270E08 rebuilds layout from the retained source string and current
    // translator. Unlike 82271BE8(...,true), it dispatches no ActionScript text
    // change event: the display tree stays alive and its timeline/focus is kept.
    for (uint32_t field : fields) movie.Native(kRebuildText, {field});
    error.clear(); return true;
}

void RememberMovieText(gfx::Movie& movie, MovieTextState state) {
    if (refreshed_movies.size() >= 64) refreshed_movies.clear();
    refreshed_movies[movie.Object()] = state;
}
}

bool RefreshNativeLocalizedText(gfx::Movie& movie, std::string& error) {
    // Both commit and rollback invalidate hidden loaded movies. Their existing
    // text is rebuilt once, immediately before they next draw.
    refreshed_movies.clear();
    text_refresh_started.store(true, std::memory_order_release);
    MovieTextState state{};
    if (!TextMovieState(movie, state)) { error = "The menu text is unavailable. Reopen Options and try again."; return false; }
    if (!RebuildMovieText(movie, state, error)) return false;
    RememberMovieText(movie, state); return true;
}

void RefreshNativeTextOnDisplay(gfx::Movie& movie) {
    if (!text_refresh_started.load(std::memory_order_acquire)) return;
    MovieTextState state{};
    if (!TextMovieState(movie, state)) return;
    const auto found = refreshed_movies.find(movie.Object());
    if (found != refreshed_movies.end() && found->second == state) return;
    std::string error;
    if (RebuildMovieText(movie, state, error)) RememberMovieText(movie, state);
}
}
