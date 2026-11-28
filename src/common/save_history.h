#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace condemned2 {
struct SaveHistoryEntry {
    std::string key;
    bool manual = false;
    std::string saved_at;
    uint64_t size = 0;
};
struct SaveHistoryState {
    uint64_t revision = 0;
    std::vector<SaveHistoryEntry> entries;
    std::string error;
};
void InitializeSaveHistory(const std::filesystem::path& data_folder,const std::filesystem::path& content_folder);
SaveHistoryState GetSaveHistory();
// Only call after the native package's successful write/flush/close transaction.
bool CaptureSavePackage(const std::filesystem::path& package);
bool ValidateHistorySave(const std::string& key,std::string& error);
bool DeleteHistorySave(const std::string& key,uint64_t expected_revision,std::string& error);
void ReportSaveHistoryError(std::string error);
}
