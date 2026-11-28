#include "forensic_input.h"
#include "native_gfx.h"

namespace condemned2 {
namespace forensic_input {
constexpr const char* player = "_root.player";
const std::string evidence = std::string(player) + ".c_PlayerEvidence";
const std::string list = evidence + ".EvidenceList_m";
const std::string choices = list + ".EVDLIST_List_mc";

bool Shown(gfx::Movie& movie, const std::string& path) {
    double alpha;
    return movie.LiveClip(path) && movie.Visible(path) &&
        movie.Number(path + "._alpha", alpha) && alpha > 0;
}

bool FalseFlag(gfx::Movie& movie, const std::string& path) {
    gfx::Value value;
    return movie.Get(path, value, 18) && value.type == 2 && value.number == 0;
}

bool TrueFlag(gfx::Movie& movie, const std::string& path) {
    gfx::Value value;
    return movie.Get(path, value, 18) && value.type == 2 && value.number != 0;
}

bool NativeStage() {
    // Same title-state/fullscreen-video ownership used by the native HUD hooks.
    return mem::IsCommitted(0x82936328) && mem::IsCommitted(0x829363E4) &&
        mem::IsCommitted(0x829363CC) && mem::IsCommitted(0x829361D8) &&
        kernel::R32(0x82936328) == 2 && !kernel::R8(0x829363E4) &&
        !kernel::R32(0x829363CC) && !kernel::R8(0x829361D8);
}
bool PresentationVisible(gfx::Movie& movie, const std::string& clip) {
    gfx::Value owner;
    double hud;
    if (!movie || !movie.LiveClip("_root") || !movie.Get(player, owner) || owner.type != 4 ||
        !NativeStage() || !movie.Number(std::string(player) + ".current_Hudstate", hud) || hud != 9 ||
        !Shown(movie, "_root") || !Shown(movie, clip)) return false;
    const std::string overlay = std::string(player) + ".c_PlayerHUD.m_Root.menu_overlay";
    // HideEvidenceItem clears SelectionMode before its 'off' timeline finishes.
    // Submission and tutorial flags also change before visible glyphs fade out.
    // Keep their presentation native; only input ownership uses those flags.
    return !movie.LiveClip(overlay) || !movie.Visible(overlay);
}
}

bool ForensicPromptsVisible(gfx::Movie& movie) {
    return forensic_input::PresentationVisible(movie, forensic_input::evidence);
}
bool CameraPromptsVisible(gfx::Movie& movie) {
    return forensic_input::PresentationVisible(movie, "_root.player.c_PlayerCameraHUD");
}

ForensicQuestionState ReadForensicQuestionState(gfx::Movie& movie) {
    using namespace forensic_input;
    ForensicQuestionState state;
    gfx::Value owner;
    if (!movie || !movie.LiveClip("_root") || !movie.Get(player, owner) || owner.type != 4) return state;
    state.owned = true;
    double hud, mode, first, last, focus;
    if (!NativeStage() || !movie.Number(std::string(player) + ".current_Hudstate", hud) || hud != 9 ||
        !Shown(movie, "_root") || !Shown(movie, evidence) || !Shown(movie, list) ||
        !Shown(movie, choices) || !Shown(movie, choices + ".evd_items") ||
        !Shown(movie, choices + ".EVD_Select") ||
        !movie.Number(evidence + ".SelectionMode", mode) || mode != 1 ||
        !movie.Number(std::string(player) + ".MinIndex", first) || first != 0 ||
        !movie.Number(std::string(player) + ".MaxIndex", last) || last < 0 || last > 4 || std::floor(last) != last ||
        !movie.Number(std::string(player) + ".FocusIndex", focus) || focus < first || focus > last || std::floor(focus) != focus)
        return state;
    // Original sprite113 contains only item1..item5; mode2 is notebook replacement.
    // HideEvidenceItem clears mode before fading, and UpdateEvidence owns focus.
    const std::string tutorial = std::string(player) + ".c_PlayerTutorialScreen";
    if (!FalseFlag(movie, evidence + ".b_isSubmittingEvidence") ||
        !FalseFlag(movie, std::string(player) + ".objGlobalEvents.m_bMessageBoxEnabled") ||
        (Shown(movie, tutorial) && Shown(movie, tutorial + ".tutorial_m_cont"))) return state;
    if (!Shown(movie, choices + ".evd_items.item" + std::to_string(unsigned(focus) + 1))) return state;
    state.active = true;
    return state;
}

ForensicActionState ReadForensicExamineState(gfx::Movie& movie) {
    using namespace forensic_input;
    ForensicActionState state;
    gfx::Value owner, submitting;
    double hud, mode;
    if (!movie || !movie.LiveClip("_root") || !movie.Get(player, owner) || owner.type != 4 ||
        !NativeStage() || !movie.Number(std::string(player) + ".current_Hudstate", hud) || hud != 9 ||
        !Shown(movie, "_root") ||
        !FalseFlag(movie, std::string(player) + ".objGlobalEvents.m_bMessageBoxEnabled")) return state;

    const std::string tutorial = std::string(player) + ".c_PlayerTutorialScreen";
    if (Shown(movie, tutorial) && Shown(movie, tutorial + ".tutorial_m_cont")) return state;
    const std::string hud_owner = std::string(player) + ".c_PlayerHUD";
    const std::string hud_root = hud_owner + ".m_Root";
    const std::string hint = hud_root + ".m_forensicHintbox";
    const std::string overlay = hud_root + ".menu_overlay";
    if (!movie.LiveClip(hud_owner)) return state;
    if (movie.LiveClip(overlay) && movie.Visible(overlay)) return state;
    // Blocking 'continue' suppresses activation even when a native LT glyph remains visible.
    state.dismiss = TrueFlag(movie, hud_owner + ".suppressActivation") &&
        Shown(movie, hud_owner) && Shown(movie, hud_root) && Shown(movie, hint) && Shown(movie, hint + ".b_prompt");
    // Camera mode hides Evidence without clearing its selection flags. Its own
    // A/Take Picture must keep the normal Interact route instead of Examine.
    state.aiming = !Shown(movie, std::string(player) + ".c_PlayerCameraHUD") &&
        FalseFlag(movie, hud_owner + ".suppressActivation") && movie.LiveClip(evidence) &&
        TrueFlag(movie, evidence + ".EvidenceMode") &&
        movie.Number(evidence + ".SelectionMode", mode) && (mode == 0 || mode == 1) &&
        movie.Get(evidence + ".b_isSubmittingEvidence", submitting, 18) && submitting.type == 2;
    // A visible native glyph still needs replacement while a hint blocks its input.
    state.examine = Shown(movie, evidence) &&
        Shown(movie, evidence + ".LTriggerPrompt") && Shown(movie, evidence + ".LTriggerPrompt.LTrigger");
    const std::string notebook = evidence + ".Notepad_m";
    const std::string detail = notebook + ".f_DetailBackground";
    const std::string submit = detail + ".ActivateY_m";
    state.submit = Shown(movie, evidence) && Shown(movie, notebook) && Shown(movie, detail) &&
        Shown(movie, submit) && Shown(movie, submit + ".y_icon");
    return state;
}
}
