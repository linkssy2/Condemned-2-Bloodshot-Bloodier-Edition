#pragma once
namespace condemned2::gfx { class Movie; }
namespace condemned2 {
struct ForensicQuestionState {
    bool owned = false;
    bool active = false;
    bool decision = false;
};
// Read-only native question ownership; unrelated movies must not clear the owner.
ForensicQuestionState ReadForensicQuestionState(gfx::Movie& movie);
// Presentation survives native question fades after input ownership has ended.
bool ForensicPromptsVisible(gfx::Movie& movie);
bool DecisionPromptsVisible(gfx::Movie& movie);
bool ChallengePromptsVisible(gfx::Movie& movie);
bool CameraPromptsVisible(gfx::Movie& movie);
struct ForensicActionState {
    bool examine = false;
    bool dismiss = false;
    bool submit = false;
    // Native evidence phase survives caption fades and answer-list transitions.
    bool aiming = false;
};
// Authored forensic actions only; does not change selection or dispatch input.
ForensicActionState ReadForensicExamineState(gfx::Movie& movie);
}
