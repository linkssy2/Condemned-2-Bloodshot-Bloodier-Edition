// The game in assets: its files, or a disc image (.iso) with this executable's xex on it. The xex must be the one
// this executable was recompiled from; another release's would run its own data under this code.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <cwctype>
#include <fstream>

#include "app/app.h"
#include "app/installed_game.h"
#include "ranges.h"
#include "core/log.h"
#include "image_symbols.h"
#include "kernel/crypto.h"
#include "kernel/disc.h"

extern const char kImageSha1[];  // the xex recompiled into this executable, written by CMake

namespace app {

namespace {

namespace fs = std::filesystem;

// assets beside the exe or in any folder above it (the build output)
fs::path FindAssets() {
    auto dir = RuntimeDir();
    std::error_code ec;
    for (int i = 0; i < 6; i++) {
        if (fs::is_directory(dir / "assets", ec)) return dir / "assets";
        if (!dir.has_parent_path() || dir.parent_path() == dir) break;
        dir = dir.parent_path();
    }
    return {};
}

bool ReadHostFile(const fs::path& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

}  // namespace

std::string Sha1(const std::vector<uint8_t>& data) {
    alignas(8) uint8_t ctx[128];
    uint8_t digest[20];
    crypto::ShaInit(ctx);
    crypto::ShaUpdate(ctx, data.data(), data.size());
    crypto::ShaFinal(ctx, digest);
    std::string hex;
    for (uint8_t b : digest) {
        hex += "0123456789abcdef"[b >> 4];
        hex += "0123456789abcdef"[b & 15];
    }
    return hex;
}

bool FindGame(GameFiles& game) {
    fs::path package_root, state;
    const bool package_valid = installed::PackageRoot(RuntimeDir(), package_root) && installed::StateDir(package_root, state);
    std::error_code pointer_error;
    if (!package_valid || fs::exists(state / "active.json", pointer_error) || pointer_error) {
        fs::path prepared;
        if (!package_valid || !installed::Resolve(package_root, prepared) || !FindPreparedGame(prepared, game)) {
#ifdef _WIN32
            MessageBoxW(nullptr, L"The prepared game files could not be verified. Open the launcher and prepare them again.",
                        kGame.short_title, MB_ICONERROR);
#else
            LOGE("The prepared game files could not be verified. Open the launcher and prepare them again.");
#endif
            return false;
        }
        return true;
    }
    if (fs::exists(state / "portable.json", pointer_error) || pointer_error) {
#ifdef _WIN32
        MessageBoxW(nullptr, L"Open the Bloodier Edition launcher and prepare your ISO and title update first.",
                    kGame.short_title, MB_ICONINFORMATION);
#else
        LOGE("Open the Bloodier Edition launcher and prepare your ISO and title update first.");
#endif
        return false;
    }
    fs::path assets = FindAssets();
    std::vector<fs::path> isos;
    std::error_code ec;
    if (!assets.empty())
        for (auto& e : fs::directory_iterator(assets, ec)) {
            std::wstring ext = e.path().extension().wstring();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
            if (ext == L".iso" && e.is_regular_file(ec)) isos.push_back(e.path());
        }
    std::sort(isos.begin(), isos.end());

    // the first copy with this xex wins, the extracted files before any image; another release is kept to offer
    GameFiles other;
    std::unique_ptr<kernel::Disc> other_disc;
    fs::path other_name;
    auto consider = [&](const fs::path& name, std::vector<uint8_t> xex, std::unique_ptr<kernel::Disc> disc) {
        std::string sha = Sha1(xex);
        bool match = sha == kImageSha1;
        LOGR("Game: %s in %s, sha1 %s%s", IMAGE_XEX, name.string().c_str(), sha.c_str(), match ? "" : ", another release");
        if (match) {
            game = {assets, std::move(xex)};
            kernel::MountDisc(std::move(disc));
            return true;
        }
        if (other_name.empty()) {
            other = {assets, std::move(xex)};
            other_disc = std::move(disc);
            other_name = name;
        }
        return false;
    };

    std::vector<uint8_t> xex;
    if (!assets.empty() && ReadHostFile(assets / IMAGE_XEX, xex) && consider(assets, std::move(xex), nullptr)) return true;
    for (const fs::path& iso : isos) {
        auto disc = std::make_unique<kernel::Disc>();
        std::string error;
        if (!disc->Open(iso, error)) {
            LOGR("game: %s: %s", iso.string().c_str(), error.c_str());
            continue;
        }
        if (!disc->Load(IMAGE_XEX, xex)) {
            LOGR("game: %s has no %s", iso.string().c_str(), IMAGE_XEX);
            continue;
        }
        if (consider(iso, std::move(xex), std::move(disc))) return true;
    }

    if (other_name.empty()) {
#ifdef _WIN32
        MessageBoxW(nullptr, kGame.missing, kGame.short_title, MB_ICONERROR);
#else
        LOGE("Game files are missing. Prepare the supported ISO and title update in the launcher.");
#endif
        return false;
    }
#ifdef _WIN32
    std::wstring text = other_name.filename().wstring() +
                        L" is a different release of the game than this build was made from, and will most likely "
                        L"crash.\n\nStart it anyway?";
    if (MessageBoxW(nullptr, text.c_str(), kGame.short_title, MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES) return false;
    game = std::move(other);
    kernel::MountDisc(std::move(other_disc));
    return true;
#else
    LOGE("The game files have an unsupported executable. Prepare the supported ISO and title update in the launcher.");
    return false;
#endif
}

bool FindPreparedGame(const fs::path& directory, GameFiles& game) {
    fs::path checked, package_root;
    std::string bytes;
    if (!installed::PackageRoot(RuntimeDir(), package_root) ||
        !installed::Generation(package_root, directory, checked) ||
        !installed::Read(checked / IMAGE_XEX, 64 * 1024 * 1024, bytes)) return false;
    std::vector<uint8_t> xex(bytes.begin(), bytes.end());
    if (Sha1(xex) != kImageSha1) return false;
    if (RussianInstalled()) {
        // Windows receives a combined layer that retains the multiplayer edits.
        auto& layer = compact::maps[0];
        const char* digest = std::getenv("C2_RUSSIAN_SHA256");
        const char* size = std::getenv("C2_RUSSIAN_SIZE");
        if (!digest || !size || !installed::Read(RussianPack() / "language.ranges", 16 * 1024 * 1024, layer.bytes) ||
            installed::Digest(layer.bytes) != digest ||
            !layer.parse(2517228532ULL, std::strtoull(size, nullptr, 10))) return false;
        compact::generation = checked;
    }
    game = {checked, std::move(xex)};
    kernel::MountDisc(nullptr);
    return true;
}

}  // namespace app
