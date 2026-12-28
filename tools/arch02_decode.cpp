#include "common/arch02_block.h"
#include <algorithm>

// Setup uses the same bounded XMem decoder as the game and shader preparation.
extern "C"
#ifdef _WIN32
__declspec(dllexport)
#else
__attribute__((visibility("default")))
#endif
int DecodeBlock(const uint8_t* data, size_t size,
                                               uint8_t* output, size_t expected) noexcept {
    if (!data || !output || !size || size > 131072) return 0;
    try {
        const auto bytes = arch02::XMem({data, size}, expected);
        std::copy(bytes.begin(), bytes.end(), output);
        return 1;
    } catch (...) {
        return 0;
    }
}
