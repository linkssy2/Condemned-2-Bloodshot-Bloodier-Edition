#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "../sdk/runtime/app/installed_game.h"
#include <cassert>
#include <iostream>

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    using namespace app::installed;
    if (argc == 3 && fs::path(argv[1]) == "--resolve") {
        fs::path resolved;
        assert(Resolve(fs::absolute(argv[2]), resolved));
        std::cout << "Prepared package activation resolved successfully\n";
        return 0;
    }
    std::string game, hash;
    const std::string id(32, 'a'), digest(64, 'b');
    const std::string valid = "{\"schema\":1,\"game\":\"assets/.installed/" + id +
        "\",\"manifest_sha256\":\"" + digest + "\",\"title_id\":\"534507EF\"}";
    assert(Parse(valid, game, hash));
    assert(game == "assets/.installed/" + id && hash == digest);
    assert(Parse(" \n" + valid + "\r\n", game, hash));
    const auto committed = valid.substr(0, valid.size() - 1) + ",\"commit_id\":\"" + id + "\"}";
    assert(Parse(committed, game, hash));
    for (const auto& bad : {"\"\"", "123", "null", "\"../escape\"", "\"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\""})
        assert(!Parse(valid.substr(0, valid.size() - 1) + ",\"commit_id\":" + bad + "}", game, hash));
    assert(!Parse(committed.substr(0, committed.size() - 1) + ",\"commit_id\":\"" + id + "\"}", game, hash));
    assert(!Parse(valid.substr(0, valid.size() - 1) + ",\"unknown\":\"" + id + "\"}", game, hash));
    assert(!Parse(valid + "garbage", game, hash));
    assert(!Parse(valid.substr(0, valid.size() - 1) + ",\"schema\":1}", game, hash));
    assert(!Parse(valid.substr(0, valid.size() - 1) + ",}", game, hash));
    for (const auto& bad : {"../escape", "assets/.installed/../escape", "C:/outside", "assets/.installed/"}) {
        auto modified = valid;
        modified.replace(modified.find("assets/.installed/"), game.size(), bad);
        assert(!Parse(modified, game, hash));
        assert(Parse(valid, game, hash));
    }
    auto modified = valid;
    modified.replace(modified.find(":1"), 2, ":\"1\"");
    assert(!Parse(modified, game, hash));
    assert(Digest("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    assert(argc == 2);
    const fs::path root = fs::absolute(argv[1]);
    assert(!fs::exists(root));
    fs::create_directories(root / "assets" / ".installed" / id);
    fs::path state;
    assert(StateDir(root, state) && state == root / "launcher");
    fs::create_directories(root / "launcher");
    assert(StateDir(root, state) && state == root / "launcher");
    fs::create_directories(root / "game");
    fs::path package;
    assert(PackageRoot(root, package) && package == root);
    assert(PackageRoot(root / "game", package) && package == root / "game"); // no marker
    const auto marker = root / "launcher" / "portable.json";
    auto mark = [&](const std::string& text) { std::ofstream(marker, std::ios::binary) << text; };
    for (const auto& text : {"{\"schema\":1,\"layout\":2}", " \n{ \"layout\" : 2, \"schema\" : 1 }\r\n"}) {
        mark(text);
        assert(PackageRoot(root, package) && package == root); // legacy binary location
#ifdef _WIN32
        assert(PackageRoot(root / "game", package) && package == root);
        assert(PackageRoot(root / "Game", package) && package == root);
#else
        assert(PackageRoot(root / "game", package) && package == root / "game");
#endif
        assert(PackageRoot(root / "tools", package) && package == root / "tools");
        assert(PackageRoot(root / "nested" / "game", package) && package == root / "nested" / "game");
    }
    for (const auto& text : {"", "{}", "{\"schema\":1}", "{\"schema\":2,\"layout\":2}",
            "{\"schema\":1,\"layout\":1}", "{\"schema\":\"1\",\"layout\":2}",
            "{\"schema\":1,\"layout\":2,\"layout\":2}", "{\"schema\":1,\"layout\":2,\"extra\":0}",
            "{\"schema\":1,\"layout\":2,}", "{\"schema\":1,\"layout\":2}garbage"}) {
        mark(text);
#ifdef _WIN32
        assert(!PackageRoot(root / "game", package));
#else
        assert(PackageRoot(root / "game", package) && package == root / "game");
#endif
        assert(PackageRoot(root, package) && package == root);
    }
    mark("{\"schema\":1,\"layout\":2}");
    const std::string manifest = "{\"schema\":1}\n";
    std::ofstream(root / "assets" / ".installed" / id / ".setup-manifest.json", std::ios::binary) << manifest;
    auto active = valid;
    active.replace(active.find(digest), digest.size(), Digest(manifest));
    std::ofstream(root / "launcher" / "active.json") << active;
    fs::path resolved;
    assert(Resolve(root, resolved));
    assert(resolved == fs::canonical(root / "assets" / ".installed" / id));
    active = active.substr(0, active.size() - 1) + ",\"commit_id\":\"" + id + "\"}";
    std::ofstream(root / "launcher" / "active.json", std::ios::trunc) << active;
    assert(Resolve(root, resolved));
#ifdef _WIN32
    assert(PackageRoot(root / "game", package) && Resolve(package, resolved));
    assert(resolved == fs::canonical(root / "assets" / ".installed" / id));
    assert(Generation(package, resolved, resolved));
#endif
    fs::rename(root / "launcher", root / ".launcher");
    assert(StateDir(root, state) && state == root / ".launcher");
    assert(Resolve(root, resolved));
#ifdef _WIN32
    assert(PackageRoot(root / "game", package) && package == root);
#endif
    fs::create_directory(root / "launcher");
    std::ofstream(root / "launcher" / "active.json") << active;
    std::ofstream(root / "launcher" / "portable.json") << "{\"schema\":1,\"layout\":2}";
    assert(!StateDir(root, state)); // Identical old/new records are still ambiguous.
    assert(!PackageRoot(root, package));
    assert(!Resolve(root, resolved));
#ifdef _WIN32
    assert(!PackageRoot(root / "game", package));
#endif
    std::ofstream(root / "launcher" / "active.json", std::ios::trunc) << "invalid";
    assert(!Resolve(root, resolved)); // A valid legacy record must not hide a conflicting new one.
    fs::remove(root / "launcher" / "active.json");
    fs::remove(root / "launcher" / "portable.json");
    assert(!StateDir(root, state)); // Empty duplicate directories are also ambiguous.
    fs::remove(root / "launcher");
    assert(StateDir(root, state) && state == root / ".launcher");
    assert(Resolve(root, resolved));
    fs::rename(root / ".launcher", root / "launcher");
    std::ofstream(root / ".launcher") << "not a state directory";
    assert(!StateDir(root, state));
    assert(!PackageRoot(root, package));
    assert(!Resolve(root, resolved));
    fs::remove(root / ".launcher");
    assert(Resolve(root, resolved));
    std::ofstream(root / "assets" / ".installed" / id / ".setup-manifest.json", std::ios::app) << "corrupt";
    assert(!Resolve(root, resolved));
    assert(!Generation(root, root, resolved));
#ifndef _WIN32
    fs::create_directory_symlink(root / "launcher", root / ".launcher");
    assert(!StateDir(root, state));
    fs::remove(root / ".launcher");
    fs::rename(root / "launcher", root / "state-data");
    fs::create_directory_symlink(root / "state-data", root / "launcher");
    assert(!StateDir(root, state));
    fs::remove(root / "launcher");
    fs::create_directory_symlink(root / "missing-state", root / "launcher");
    assert(!StateDir(root, state));
    fs::remove(root / "launcher");
    const auto linked = root / "assets" / ".installed" / std::string(32, 'c');
    fs::create_directory_symlink(root / "assets" / ".installed" / id, linked);
    assert(!Generation(root, linked, resolved));
    assert(!Read(linked / ".setup-manifest.json", 1024, modified));
#endif
    std::cout << "Installed asset parser, traversal, manifest integrity and activation checks passed\n";
}
