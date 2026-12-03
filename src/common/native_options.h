#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace condemned2 {
struct NativeOptionsValues {
    double sound_fx = .75, music = .75, speech = 1, gamma = .5, look_speed = .5;
    bool invert_y = false, crosshairs = false, subtitles = false, vibration = true;
    uint32_t control_scheme = 0; // Authored schemes A, B, C (0..2).
    uint32_t text_language = 1; // Resolved Xbox language ID: English (1), French (4), Spanish (5), Italian (6).
    bool operator==(const NativeOptionsValues&) const = default;
};
enum class NativeOptionsResult { None, Applied, Failed, RollbackFailed, Closed };
struct NativeOptionsState {
    uint64_t generation = 0, request = 0;
    bool active = false, ready = false, main_menu = false, pending = false, exit_pending = false, suspended = false;
    NativeOptionsResult result = NativeOptionsResult::None;
    NativeOptionsValues values;
    std::string error;
};
NativeOptionsState GetNativeOptionsState();
uint64_t RequestNativeOptionsApply(uint64_t generation, const NativeOptionsValues& values);
uint64_t RequestNativeOptionsExit(uint64_t generation);
bool ValidateNativeOptions(const NativeOptionsValues& values);

struct NativeSaveEntry {
    uint32_t id = 0; // 0 selects the exact native checkpoint.
    std::string label, detail;
    bool loadable = true;
    std::string key;
};
struct NativeSavesState {
    uint64_t generation = 0, request = 0;
    bool ready = false, pending = false;
    std::vector<NativeSaveEntry> entries;
    std::string error;
    bool can_save = false, saving = false;
    std::string save_unavailable;
};
NativeSavesState GetNativeSavesState();
uint64_t RequestNativeSaveLoad(uint64_t generation,uint32_t id,const std::string& expected_key = {});
uint64_t RequestNativeSaveCurrent(uint64_t generation);
uint64_t RequestNativeSaveDelete(uint64_t generation,uint32_t id,const std::string& expected_key,uint64_t expected_revision);

enum class SaveNoticeKind { None, Saving, Saved, Loading, Error, PreparingLoad };
struct SaveNotice {
    SaveNoticeKind kind = SaveNoticeKind::None;
    std::string text;
    uint64_t serial = 0;
};
void PublishSaveNotice(SaveNoticeKind kind,std::string text);
SaveNotice GetSaveNotice();
// Input reads this without taking the native queue or UI mutex.
bool NativeLoadPreparing();
// Retain one cover frame when native loading starts after the guest draw.
bool TakeNativeLoadCover();

// The native draw thread owns these queue endpoints. No UI lock is held while
// a guest method runs; generation/request IDs reject stale completions.
namespace native_options {
enum class CommandKind { None, Apply, Exit, LoadCheckpoint, SaveCurrent, DeleteSave };
struct Command { CommandKind kind = CommandKind::None; uint64_t generation = 0, request = 0; NativeOptionsValues values; std::string save_record, save_key; uint64_t history_revision = 0; };
// movie is the title's 8200B5A0 wrapper received by Options callbacks (r4),
// identical to the Display receiver. It is not the underlying GFx view at +4.
void Begin(uint32_t movie, bool main_menu);
void End(uint32_t movie);
uint32_t Movie();
void Publish(uint64_t generation, const NativeOptionsValues& values);
void PublishSaves(uint64_t generation,std::vector<NativeSaveEntry> entries,std::string record,std::string error = {},bool ready = true,
                  bool can_save = false,std::string save_unavailable = {});
void Suspend(uint64_t generation, bool suspended);
Command Take(uint64_t generation);
void Complete(const Command& command, NativeOptionsResult result, const NativeOptionsValues& values, std::string error = {});
}
}
