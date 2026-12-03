// Isolated production achievement-store check. Never opens a user profile.
#include <cassert>
#include <chrono>
#include <filesystem>
#include <cstdio>
#include "xam/xam.h"
#include "core/log.h"

namespace {
xex::Image image;
uint8_t guest_memory[4096]{};
std::string directory;
void Put16(size_t at, uint16_t n) { image.memory[at] = uint8_t(n >> 8); image.memory[at+1] = uint8_t(n); }
void Put32(size_t at, uint32_t n) { Put16(at, uint16_t(n >> 16)); Put16(at+2, uint16_t(n)); }
void Write(std::initializer_list<uint32_t> ids) {
    kernel::W32(64, uint32_t(ids.size())); kernel::W32(68, 128);
    uint32_t at = 128;
    for (auto id : ids) { kernel::W32(at, 0); kernel::W32(at+4, id); at += 8; }
    uint32_t result = 0xDEADBEEF;
    assert(xam::AchievementsMessage(0xB0008, 64, result) && result == 0);
}
}
namespace kernel {
uint8_t* g_base = guest_memory;
const xex::Image& LoadedImage() { return image; }
const std::string& DataDir() { return directory; }
}
namespace logx { void Write(Level, const char*, ...) {} }

int main(int argc, char** argv) {
    assert(argc == 2);
    directory = (std::filesystem::absolute(argv[1]) /
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())).string();
    std::filesystem::create_directories(directory);
    // Minimal SPA containing three different achievement IDs. The real parser and
    // writer are linked unchanged; no game data or unlock criteria are simulated.
    image.title_id = 0x534507D3; image.base = 0x82000000;
    image.memory.resize(24+18+14+3*36);
    image.resources.push_back({"534507D3", image.base, uint32_t(image.memory.size())});
    Put32(0, 0x58444246); Put32(4, 1); Put32(8, 1); Put32(12, 1);
    Put16(24, 1); Put32(30, 0x58414348); Put32(38, 14+3*36);
    Put32(42, 0x58414348); Put16(54, 3);
    for (int i=0; i<3; ++i) { Put16(56+i*36, uint16_t(i+1)); Put16(68+i*36, 10); }
    auto list = xam::Achievements(); assert(list.size()==3);
    for (auto& a:list) assert(!a.unlocked && a.gamerscore==10);
    uint32_t untouched=123;
    assert(!xam::AchievementsMessage(0xFFFF, 0, untouched) && untouched==123);
    Write({1});
    list=xam::Achievements(); assert(list[0].unlocked && !list[1].unlocked);
    auto stamp=list[0].unlocked;
    assert(xam::TakeUnlocked()==std::vector<uint16_t>{1});
    Write({1,999}); assert(xam::TakeUnlocked().empty());
    assert(xam::Achievements()[0].unlocked==stamp);
    Write({2,3}); assert((xam::TakeUnlocked()==std::vector<uint16_t>{2,3}));
    const auto file=directory+"/achievements.bin";
    assert(std::filesystem::file_size(file)==48);
    xam::UseAchievementsFile(file); list=xam::Achievements();
    for(auto& a:list) assert(a.unlocked);
    assert(list[0].unlocked==stamp && xam::TakeUnlocked().empty());
    xam::UseAchievementsFile(directory+"/separate.bin");
    for(auto& a:xam::Achievements()) assert(!a.unlocked);
    xam::UseAchievementsFile(file);
    for(auto& a:xam::Achievements()) assert(a.unlocked);
    std::puts("PASS production SPA parsing, guest write message, batched unlocks, duplicate/unknown IDs, notification queue, persistence and isolated store switching");
}
