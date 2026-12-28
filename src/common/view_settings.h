#pragma once
#include <cstdint>
#include <string>

namespace condemned2 {
inline constexpr uint32_t kOriginalReticleColor = 0x1000000;
struct ViewPreferences {
    uint32_t world_fov_percent = 100;
    uint32_t weapon_fov_percent = 100;
    bool show_hud = true;
    uint32_t reticle_percent = 100;
    uint32_t reticle_color = kOriginalReticleColor;
    bool movie_fill = false;
    bool cutscene_borders = true;
    uint32_t movie_zoom_percent = 100;
    bool skip_intro = false;
    bool operator==(const ViewPreferences&) const = default;
};
ViewPreferences GetViewPreferences();
inline bool SkipIntroEnabled() { return GetViewPreferences().skip_intro; }
bool ValidateViewPreferences(const ViewPreferences& value, std::string* error = nullptr);
bool SetViewPreferences(const ViewPreferences& value, std::string* error = nullptr);
void LoadViewSettings(const void* table);
void SaveViewSettings(void* table);
}
