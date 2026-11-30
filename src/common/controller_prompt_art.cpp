#include "controller_prompt_art.h"
#include "controller_prompt_pixels.h"
#include <array>
#include <cstring>
#include <vector>

namespace condemned2 {
namespace {
int FindSprite(std::string_view token) {
    for (unsigned i = 0; i < std::size(controller_art_data::entries); ++i)
        if (token == controller_art_data::entries[i].token) return int(i);
    return -1;
}

std::vector<uint8_t> DecodePixels() {
    constexpr std::string_view alphabet = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-;<=>?@^_`{|}~";
    constexpr std::string_view encoded{controller_art_data::pixels, sizeof(controller_art_data::pixels) - 1};
    if (encoded.size() % 5) return {};
    std::array<int, 256> digits;
    digits.fill(-1);
    for (unsigned i = 0; i < alphabet.size(); ++i) digits[uint8_t(alphabet[i])] = int(i);
    std::vector<uint8_t> packed;
    packed.reserve(encoded.size() / 5 * 4);
    for (size_t i = 0; i < encoded.size(); i += 5) {
        uint64_t value = 0;
        for (unsigned j = 0; j < 5; ++j) {
            const int digit = digits[uint8_t(encoded[i + j])];
            if (digit < 0) return {};
            value = value * 85 + unsigned(digit);
        }
        if (value > UINT32_MAX) return {};
        for (int shift = 24; shift >= 0; shift -= 8) packed.push_back(uint8_t(value >> shift));
    }
    if (packed.size() < controller_art_data::packed_size) return {};
    packed.resize(controller_art_data::packed_size);
    std::vector<uint8_t> output;
    output.reserve(controller_art_data::decoded_size);
    for (size_t at = 0; at < packed.size();) {
        const unsigned command = packed[at++];
        const unsigned count = command < 128 ? command + 1 : command - 127;
        const unsigned bytes = command < 128 ? count * 4 : 4;
        if (bytes > packed.size() - at || output.size() + count * 4 > controller_art_data::decoded_size) return {};
        for (unsigned i = 0; i < count; ++i) {
            const auto* pixel = packed.data() + at + (command < 128 ? i * 4 : 0);
            output.insert(output.end(), pixel, pixel + 4);
        }
        at += bytes;
    }
    return output.size() == controller_art_data::decoded_size ? output : std::vector<uint8_t>{};
}
}

const char* ControllerPromptToken(input::PadFamily family, ControllerPromptButton button) {
    const unsigned index = unsigned(button);
    if (index > unsigned(ControllerPromptButton::BothTriggers)) return nullptr;
    unsigned offset;
    if (family == input::PadFamily::PlayStation) offset = index == 16 ? 32 : index;
    else if (family == input::PadFamily::Nintendo) offset = index == 16 ? 33 : 16 + index;
    else return nullptr; // Xbox keeps the authored native art.
    return controller_art_data::entries[offset].token;
}
bool IsControllerPromptToken(std::string_view token) { return FindSprite(token) >= 0; }

ControllerPromptSprite ControllerPromptPixels(std::string_view token) {
    const int index = FindSprite(token);
    if (index < 0) return {};
    static const auto pixels = DecodePixels();
    const auto& sprite = controller_art_data::entries[index];
    const size_t size = size_t(sprite.width) * sprite.height * 4;
    if (sprite.offset > pixels.size() || size > pixels.size() - sprite.offset) return {};
    return {sprite.width, sprite.height, pixels.data() + sprite.offset, unsigned(index)};
}
}
