// Link real native readiness into the mouse-routing fixture without replacing
// its existing focused selection/activation mocks.
#define NativeMergedOptionsReady ProductionNativeMergedOptionsReady
#define NativePcOptionsFocus ProductionNativePcOptionsFocus
#define FocusNativePcOption ProductionFocusNativePcOption
#define ClearNativePcOptionsFocus ProductionClearNativePcOptionsFocus
#define HandleNativeOptionsKey ProductionHandleNativeOptionsKey
#include "../src/common/native_options.cpp"
#include "../src/game/options_bridge.cpp"

// Save workflows belong to test_options_bridge; mouse readiness must never enter them.
namespace condemned2 {
[[noreturn]] void UnexpectedMouseSaveCall() { std::fputs("FAIL: mouse fixture entered unrelated save workflow\n",stderr);std::abort(); }
uint32_t NativeTextLanguage() { return 1; }
bool ApplyNativeTextLanguage(gfx::Movie&,uint32_t,std::string&) { UnexpectedMouseSaveCall(); }
bool SaveHotkeyPending() { UnexpectedMouseSaveCall(); }
SaveHotkey TakeSaveHotkey() { UnexpectedMouseSaveCall(); }
PromptState GetPromptState() { UnexpectedMouseSaveCall(); }
SaveHistoryState GetSaveHistory() { UnexpectedMouseSaveCall(); }
bool ValidateHistorySave(const std::string&,std::string&) { UnexpectedMouseSaveCall(); }
bool DeleteHistorySave(const std::string&,uint64_t,std::string&) { UnexpectedMouseSaveCall(); }
void ReportSaveHistoryError(std::string) { UnexpectedMouseSaveCall(); }
bool RefreshNativeSaveCatalog(gfx::Movie&,std::string&) { UnexpectedMouseSaveCall(); }
int NativeSaveMission(gfx::Movie&,std::string_view) { UnexpectedMouseSaveCall(); }
bool NativeSaveAllowed(gfx::Movie&) { UnexpectedMouseSaveCall(); }
bool BeginNativeArchiveLoad(gfx::Movie&,const std::string&,std::string&) { UnexpectedMouseSaveCall(); }
bool BeginNativeMenuArchiveLoad(gfx::Movie&,const std::string&,std::string&) { UnexpectedMouseSaveCall(); }
bool BeginNativeCheckpointLoad(gfx::Movie&,std::string&) { UnexpectedMouseSaveCall(); }
bool BeginNativeMenuCheckpointLoad(gfx::Movie&,std::string&) { UnexpectedMouseSaveCall(); }
bool BeginNativeLatestLoad(gfx::Movie&,std::string&) { UnexpectedMouseSaveCall(); }
bool BeginNativeSaveCurrent(gfx::Movie&,std::string&) { UnexpectedMouseSaveCall(); }
bool NativeArchiveLoadPending() { UnexpectedMouseSaveCall(); }
std::string TakeNativeArchiveLoadError() { UnexpectedMouseSaveCall(); }
bool CloseNativeOptionsForLoad(gfx::Movie&,bool,std::string&) { UnexpectedMouseSaveCall(); }
void CancelNativeOptionsLoadExit() { UnexpectedMouseSaveCall(); }
bool NativeProfileSaveReady(gfx::Movie&,bool&,std::string&) { UnexpectedMouseSaveCall(); }
}
