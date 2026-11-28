"""Compile the exact production path readers without bringing in the host UI."""
from pathlib import Path
source = Path('sdk/runtime/app/game_code.cpp').read_text()
def body(start, end):
    at = source.index(start)
    return source[at:source.index(end, at)]
functions = body('struct Image {', '// as CMakePresets')
functions += body('fs::path CompilerDir()', 'std::vector<Image> Images()')
functions += body('uint32_t PartitionCount(', '// the newest of what')
header = '''#include <filesystem>
#include <fstream>
#include <string>
#include <toml++/toml.hpp>
namespace app {
std::filesystem::path ExeDir();
namespace { namespace fs = std::filesystem;
''' + functions + '\n}}\n'
Path('evidence/windows-native-tool-motion-123/game-code-fixture-include/game_code_path_functions.h').write_text(header)
