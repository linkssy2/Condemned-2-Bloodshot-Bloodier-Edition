#pragma once
#include <filesystem>
#include <string>

namespace condemned2 {
struct PcSaveInfo {
    std::filesystem::path data_folder;
    std::filesystem::path save_folder;
    std::filesystem::path backup_folder;
    std::string status;
    bool portable = true;
};
// Called before guest boot. False means portable storage is unavailable.
bool SelectPcSaveDirectory(const std::filesystem::path& portable,
                           std::filesystem::path& selected, std::string& error);
PcSaveInfo GetPcSaveInfo();
}
