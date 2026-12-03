#pragma once
struct ImDrawData;
namespace gpu {
class Backend;
// These run under app::UiLock. Public texture handles keep their CPU pixels
// across device changes; only the draw commands receive native handles.
void BeginUiTextures(Backend& backend);
void EndUiTextures(ImDrawData* draws);
void DetachUiTextures(Backend& backend);
}
