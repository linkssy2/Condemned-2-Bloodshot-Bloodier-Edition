#include <cassert>
#include <cstdio>
#include "../third_party/rexliveless/src/log.h"

int main() {
    using rexglue_guide::FormatLog;
    assert(FormatLog("No arguments") == "No arguments");
    assert(FormatLog("{} {} {}", "text", -1, uint8_t(255)) == "text -1 255");
    assert(FormatLog("{:04X} {:08X} {:016X} {}", 0xabu, 0x1234u, uint64_t(0x90000), 42) ==
           "00AB 00001234 0000000000090000 42");
    assert(FormatLog("{{{}}} and }}", "value") == "{value} and }");
    bool rejected = false;
    try { FormatLog("{}"); } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    rejected = false;
    try { FormatLog("{:02X}", 1); } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);
    std::puts("Guide diagnostics: text, integer values, exact hex widths, braces and format validation passed.");
}
