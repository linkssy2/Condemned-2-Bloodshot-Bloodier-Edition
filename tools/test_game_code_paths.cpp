// Real configuration discovery/counting; never launches a compiler or game.
#include "game_code_path_functions.h"
#include <cassert>
#include <iostream>
namespace { std::filesystem::path fixture_root; }
namespace app { std::filesystem::path ExeDir() { return fixture_root; } }
int wmain(int argc, wchar_t** argv) {
    assert(argc == 2);
    fixture_root = std::filesystem::absolute(argv[1]);
    const auto config = app::ConfigFor(L"Condemned2");
    if (config.empty()) { std::cerr << "FAIL: real ConfigFor did not find the existing game config\n"; return 1; }
    app::Image image{L"Condemned2", "default.xex", config};
    if (app::PartitionCount(image) != 64) { std::cerr << "FAIL: real PartitionCount did not read all 64 partitions\n"; return 1; }
    assert(app::ConfigFor(L"UnknownGame").empty());
    image.config = fixture_root / "missing.toml";
    assert(app::PartitionCount(image) == 0);
    std::cout << "PASS: production game-code configuration discovery, partition count and missing-config handling\n";
}
