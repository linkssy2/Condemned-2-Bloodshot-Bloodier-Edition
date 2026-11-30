#pragma once

#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/sha.h>
#endif
#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <string>
#include <string_view>

namespace app::installed {
namespace fs = std::filesystem;

#ifndef _WIN32
inline bool PlainPath(fs::path path) {
    std::error_code ec;
    path = fs::absolute(path, ec);
    if (ec) return false;
    for (;;) {
        const auto status = fs::symlink_status(path, ec);
        if (ec || fs::is_symlink(status)) return false;
        if (path == path.root_path()) return true;
        path = path.parent_path();
    }
}
#endif

inline bool Read(const fs::path& path, size_t limit, std::string& data) {
#ifndef _WIN32
    if (!PlainPath(path)) return false;
#endif
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) return false;
    const auto size = input.tellg();
    if (size < 0 || uint64_t(size) > limit) return false;
    data.resize(size_t(size));
    input.seekg(0);
    return data.empty() || bool(input.read(data.data(), size));
}

inline bool Hex(const std::string& text, size_t size) {
    return text.size() == size && text.find_first_not_of("0123456789abcdef") == std::string::npos;
}

inline bool StateDir(const fs::path& root, fs::path& result) {
    const std::array paths{root / "launcher", root / ".launcher"};
    std::array<bool, 2> present{};
    for (size_t i = 0; i < paths.size(); ++i) {
        std::error_code ec;
        const auto status = fs::symlink_status(paths[i], ec);
        if (ec && ec != std::errc::no_such_file_or_directory) return false;
        present[i] = fs::exists(status);
        if (!present[i]) continue;
        if (!fs::is_directory(status) || fs::is_symlink(status)) return false;
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(paths[i].c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || attributes & FILE_ATTRIBUTE_REPARSE_POINT) return false;
#endif
    }
    // Two state directories are ambiguous even when their current records match.
    if (present[0] && present[1]) return false;
    result = paths[present[1] ? 1 : 0];
    return true;
}

// Organized Windows packages keep binaries in game/ and the launcher/assets
// beside that directory. An invalid marker must never fall through to the
// developer asset search. Legacy packages and native Linux retain the exe root.
inline bool PackageRoot(const fs::path& executable_directory, fs::path& result) {
    result = executable_directory;
    fs::path state;
    if (!StateDir(executable_directory, state)) return false;
#ifdef _WIN32
    if (_wcsicmp(executable_directory.filename().c_str(), L"game") != 0) return true;
    const auto parent = executable_directory.parent_path();
    if (!StateDir(parent, state)) return false;
    const auto marker = state / "portable.json";
    std::error_code ec;
    if (!fs::exists(marker, ec)) return !ec;
    std::string text;
    static const std::regex layout(
        R"(^\s*\{\s*("schema"\s*:\s*1\s*,\s*"layout"\s*:\s*2|"layout"\s*:\s*2\s*,\s*"schema"\s*:\s*1)\s*\}\s*$)");
    if (!Read(marker, 4096, text) || !std::regex_match(text, layout)) return false;
    result = parent;
#endif
    return true;
}

// Legacy records have four fields; transactional updates add a commit identity.
inline bool Parse(const std::string& text, std::string& game, std::string& hash) {
    static const std::regex object(R"(^\s*\{([\s\S]*)\}\s*$)");
    static const std::regex field(R"json(\s*"([a-z_][a-z_0-9]*)"\s*:\s*("([^"\\]*)"|([0-9]+))\s*)json");
    std::smatch match;
    if (!std::regex_match(text, match, object)) return false;
    const std::string body = match[1];
    std::map<std::string, std::pair<std::string, bool>> values;
    auto at = body.cbegin();
    while (at != body.cend()) {
        std::match_results<std::string::const_iterator> item;
        if (!std::regex_search(at, body.cend(), item, field, std::regex_constants::match_continuous)) return false;
        const bool quoted = item[3].matched;
        if (!values.emplace(item[1], std::pair{quoted ? item[3].str() : item[4].str(), quoted}).second) return false;
        at = item[0].second;
        if (at == body.cend()) break;
        if (*at++ != ',' || at == body.cend()) return false;
    }
    const auto commit = values.find("commit_id");
    if (commit != values.end() && (!commit->second.second || !Hex(commit->second.first, 32))) return false;
    if (values.size() != (commit == values.end() ? 4u : 5u) || values["schema"] != std::pair{std::string("1"), false} ||
        !values["game"].second || !values["manifest_sha256"].second || !values["title_id"].second) return false;
    game = values["game"].first;
    hash = values["manifest_sha256"].first;
    constexpr std::string_view prefix = "assets/.installed/";
    const auto title = values["title_id"].first;
    return game.starts_with(prefix) && Hex(game.substr(prefix.size()), 32) && Hex(hash, 64) &&
           title.size() == 8 && title.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
}

inline bool Generation(const fs::path& root, const fs::path& candidate, fs::path& result) {
#ifndef _WIN32
    if (!PlainPath(root / "assets" / ".installed") || !PlainPath(candidate)) return false;
#endif
    std::error_code ec;
    const auto base = fs::canonical(root / "assets" / ".installed", ec);
    if (ec) return false;
    result = fs::canonical(candidate, ec);
    if (ec || !fs::is_directory(result, ec) || !Hex(result.filename().string(), 32)) return false;
#ifdef _WIN32
    return _wcsicmp(base.c_str(), result.parent_path().c_str()) == 0;
#else
    return base == result.parent_path();
#endif
}

inline std::string Digest(const std::string& data) {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return {};
    std::array<unsigned char, 32> digest{};
    const auto status = BCryptHash(algorithm, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), ULONG(data.size()), digest.data(), ULONG(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) return {};
#else
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest{};
    if (!SHA256(reinterpret_cast<const unsigned char*>(data.data()), data.size(), digest.data())) return {};
#endif
    std::string result;
    for (const auto byte : digest) {
        result += "0123456789abcdef"[byte >> 4];
        result += "0123456789abcdef"[byte & 15];
    }
    return result;
}

inline bool Resolve(const fs::path& root, fs::path& result) {
    std::string text, game, hash, manifest;
    fs::path state;
    return StateDir(root, state) && Read(state / "active.json", 4096, text) && Parse(text, game, hash) &&
           Generation(root, root / game, result) && Read(result / ".setup-manifest.json", 1024 * 1024, manifest) &&
           Digest(manifest) == hash;
}
} // namespace app::installed
