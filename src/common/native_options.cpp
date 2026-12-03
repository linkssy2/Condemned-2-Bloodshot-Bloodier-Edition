#include "native_options.h"
#include <cmath>
#include <mutex>
#include <algorithm>
#include <atomic>

namespace condemned2 {
namespace {
std::mutex mutex;
NativeOptionsState state;
native_options::Command queued;
NativeSavesState save_catalog;
std::string checkpoint_record;
uint32_t native_movie = 0;
uint64_t next_request = 0;
SaveNotice save_notice;
std::atomic<bool> preparing_load{false};
bool load_cover=false;
}
bool ValidateNativeOptions(const NativeOptionsValues& value) {
    for (double n : {value.sound_fx,value.music,value.speech,value.gamma,value.look_speed})
        if (!std::isfinite(n) || n < 0 || n > 1) return false;
    return value.control_scheme <= 2 && (value.text_language == 1 || value.text_language == 4 ||
                                       value.text_language == 5 || value.text_language == 6);
}
NativeOptionsState GetNativeOptionsState() { std::lock_guard lock(mutex); return state; }
NativeSavesState GetNativeSavesState() { std::lock_guard lock(mutex); return save_catalog; }
void PublishSaveNotice(SaveNoticeKind kind,std::string text) {
    std::lock_guard lock(mutex);save_notice={kind,std::move(text),save_notice.serial+1};
    if(kind==SaveNoticeKind::PreparingLoad)load_cover=true;
    else if(kind!=SaveNoticeKind::Loading)load_cover=false;
    preparing_load.store(kind==SaveNoticeKind::PreparingLoad,std::memory_order_relaxed);
}
SaveNotice GetSaveNotice() { std::lock_guard lock(mutex);return save_notice; }
bool NativeLoadPreparing() { return preparing_load.load(std::memory_order_relaxed); }
bool TakeNativeLoadCover() {
    std::lock_guard lock(mutex);
    if(save_notice.kind==SaveNoticeKind::PreparingLoad)return true;
    const bool cover=save_notice.kind==SaveNoticeKind::Loading&&load_cover;
    load_cover=false;return cover;
}
uint64_t RequestNativeSaveLoad(uint64_t generation,uint32_t id,const std::string& expected_key) {
    std::lock_guard lock(mutex);
    const auto selected=std::find_if(save_catalog.entries.begin(),save_catalog.entries.end(),[&](const auto& entry){return entry.id==id&&entry.loadable;});
    if(!state.active||!state.ready||state.generation!=generation||state.pending||state.suspended||!save_catalog.ready||save_catalog.generation!=generation||
       selected==save_catalog.entries.end()||(id==0?checkpoint_record.empty()||(!expected_key.empty()&&expected_key!=checkpoint_record):selected->key.empty()||selected->key!=expected_key))return 0;
    state.request=++next_request;state.pending=true;state.result=NativeOptionsResult::None;state.error.clear();
    save_catalog.request=state.request;save_catalog.pending=true;save_catalog.error.clear();
    queued={native_options::CommandKind::LoadCheckpoint,generation,state.request,{},checkpoint_record,id==0?std::string():selected->key};
    return state.request;
}
uint64_t RequestNativeSaveCurrent(uint64_t generation) {
    std::lock_guard lock(mutex);
    if(!state.active||!state.ready||state.main_menu||state.generation!=generation||state.pending||state.suspended||
       !save_catalog.ready||save_catalog.generation!=generation||!save_catalog.can_save)return 0;
    state.request=++next_request;state.pending=true;state.result=NativeOptionsResult::None;state.error.clear();
    save_catalog.request=state.request;save_catalog.pending=save_catalog.saving=true;save_catalog.error.clear();
    queued={native_options::CommandKind::SaveCurrent,generation,state.request,{}};
    return state.request;
}
uint64_t RequestNativeSaveDelete(uint64_t generation,uint32_t id,const std::string& expected_key,uint64_t expected_revision) {
    std::lock_guard lock(mutex);
    const auto selected=std::find_if(save_catalog.entries.begin(),save_catalog.entries.end(),[&](const auto& entry){return entry.id==id;});
    if(!id||expected_key.empty()||!state.active||!state.ready||state.generation!=generation||state.pending||state.suspended||
       !save_catalog.ready||save_catalog.generation!=generation||selected==save_catalog.entries.end()||selected->key!=expected_key||
       save_notice.kind==SaveNoticeKind::Saving||save_notice.kind==SaveNoticeKind::Loading||save_notice.kind==SaveNoticeKind::PreparingLoad)return 0;
    state.request=++next_request;state.pending=true;state.result=NativeOptionsResult::None;state.error.clear();
    save_catalog.request=state.request;save_catalog.pending=true;save_catalog.error.clear();
    queued={native_options::CommandKind::DeleteSave,generation,state.request,{}, {},expected_key,expected_revision};
    return state.request;
}
uint64_t RequestNativeOptionsApply(uint64_t generation, const NativeOptionsValues& values) {
    std::lock_guard lock(mutex);
    if (!state.active || !state.ready || state.pending || state.suspended || state.generation != generation || !ValidateNativeOptions(values)) return 0;
    state.request = ++next_request; state.pending = true; state.result = NativeOptionsResult::None; state.error.clear();
    queued = {native_options::CommandKind::Apply,generation,state.request,values};
    return state.request;
}
uint64_t RequestNativeOptionsExit(uint64_t generation) {
    std::lock_guard lock(mutex);
    if (!state.active || !state.ready || state.pending || state.suspended || state.generation != generation) return 0;
    state.request = ++next_request; state.pending = state.exit_pending = true;
    state.result = NativeOptionsResult::None; state.error.clear();
    queued = {native_options::CommandKind::Exit,generation,state.request,{}};
    return state.request;
}
namespace native_options {
void Begin(uint32_t movie, bool main_menu) {
    std::lock_guard lock(mutex);
    if (!movie || native_movie) return;
    const uint64_t generation = state.generation + 1;
    state = {}; state.generation = generation; state.active = true; state.main_menu = main_menu;
    save_catalog={};save_catalog.generation=generation;checkpoint_record.clear();
    native_movie = movie; queued = {};
}
void End(uint32_t movie) {
    std::lock_guard lock(mutex);
    if (!movie || movie != native_movie) return;
    native_movie = 0; queued = {}; state.active = state.ready = state.pending = state.exit_pending = state.suspended = false;
    state.result = NativeOptionsResult::Closed; state.error.clear();
    save_catalog.ready=save_catalog.pending=false;checkpoint_record.clear();
}
uint32_t Movie() { std::lock_guard lock(mutex); return native_movie; }
void Publish(uint64_t generation, const NativeOptionsValues& values) {
    std::lock_guard lock(mutex);
    if (state.active && state.generation == generation && !state.pending && ValidateNativeOptions(values)) {
        state.values = values; state.ready = true;
    }
}
void PublishSaves(uint64_t generation,std::vector<NativeSaveEntry> entries,std::string record,std::string error,bool ready,bool can_save,std::string save_unavailable) {
    std::lock_guard lock(mutex);
    if(!state.active||state.generation!=generation||save_catalog.pending)return;
    // The confirmation retains raw identity even when two checkpoint labels match.
    for(auto& entry:entries)if(entry.id==0)entry.key=record;
    save_catalog.generation=generation;save_catalog.entries=std::move(entries);save_catalog.error=std::move(error);save_catalog.ready=ready;
    checkpoint_record=std::move(record);
    save_catalog.can_save=can_save;save_catalog.save_unavailable=std::move(save_unavailable);save_catalog.saving=false;
}
void Suspend(uint64_t generation, bool suspended) {
    std::lock_guard lock(mutex);
    if (state.active && state.generation == generation) state.suspended = suspended;
}
Command Take(uint64_t generation) {
    std::lock_guard lock(mutex);
    if (!state.active || state.generation != generation) return {};
    const Command command = queued; queued = {}; return command;
}
void Complete(const Command& command, NativeOptionsResult result, const NativeOptionsValues& values, std::string error) {
    std::lock_guard lock(mutex);
    if (!state.active || state.generation != command.generation || state.request != command.request || !state.pending) return;
    state.pending = state.exit_pending = false; state.result = result; state.error = std::move(error);
    if(command.kind==CommandKind::LoadCheckpoint||command.kind==CommandKind::SaveCurrent||command.kind==CommandKind::DeleteSave){save_catalog.pending=save_catalog.saving=false;save_catalog.error=state.error;}
    if (ValidateNativeOptions(values)) { state.values = values; state.ready = true; }
    // A failed rollback invalidates the old snapshot. The next native draw must
    // capture the actual remaining values before another Apply can be admitted.
    if (result == NativeOptionsResult::RollbackFailed) state.ready = false;
}
}
}
