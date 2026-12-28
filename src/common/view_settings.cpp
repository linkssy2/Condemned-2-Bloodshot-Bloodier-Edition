#include "view_settings.h"
#include "app/app.h"
#include "core/log.h"
#include <toml++/toml.hpp>

namespace condemned2 {
namespace {
ViewPreferences preferences;
}
ViewPreferences GetViewPreferences() {
    std::lock_guard lock(app::UiLock());
    return preferences;
}
bool ValidateViewPreferences(const ViewPreferences& value, std::string* error) {
    if (value.world_fov_percent < 50 || value.world_fov_percent > 200 ||
        value.weapon_fov_percent < 50 || value.weapon_fov_percent > 150 ||
        value.reticle_percent > 200 || value.reticle_color > kOriginalReticleColor ||
        value.movie_zoom_percent < 100 || value.movie_zoom_percent > 150) {
        if (error) *error = "View settings are outside their supported ranges.";
        return false;
    }
    if (error) error->clear();
    return true;
}
bool SetViewPreferences(const ViewPreferences& value, std::string* error) {
    if (!ValidateViewPreferences(value, error)) return false;
    std::lock_guard lock(app::UiLock());
    preferences = value;
    return true;
}
void LoadViewSettings(const void* value) {
    const auto& root = *static_cast<const toml::table*>(value);
    const auto* node = root.get("view");
    if (!node) return;
    const auto* table = node->as_table();
    if (!table) { LOGR("view: invalid settings section ignored"); return; }
    auto next = GetViewPreferences();
    bool valid = true;
    auto read = [&]<typename T>(const char* key, T& target) {
        if (const auto* field = table->get(key)) {
            if (const auto parsed = field->value<T>()) target = *parsed;
            else valid = false;
        }
    };
    read("world_fov_percent", next.world_fov_percent);
    read("weapon_fov_percent", next.weapon_fov_percent);
    read("show_hud", next.show_hud);
    read("reticle_percent", next.reticle_percent);
    read("reticle_color", next.reticle_color);
    read("movie_fill", next.movie_fill);
    read("cutscene_borders", next.cutscene_borders);
    read("movie_zoom_percent", next.movie_zoom_percent);
    read("skip_intro", next.skip_intro);
    if (!valid || !SetViewPreferences(next)) LOGR("view: invalid settings ignored");
}
void SaveViewSettings(void* value) {
    auto& root = *static_cast<toml::table*>(value);
    const auto view = GetViewPreferences();
    root.insert_or_assign("view", toml::table{
        {"world_fov_percent", int64_t(view.world_fov_percent)},
        {"weapon_fov_percent", int64_t(view.weapon_fov_percent)},
        {"show_hud", view.show_hud},
        {"reticle_percent", int64_t(view.reticle_percent)},
        {"reticle_color", int64_t(view.reticle_color)},
        {"movie_fill", view.movie_fill},
        {"cutscene_borders", view.cutscene_borders},
        {"movie_zoom_percent", int64_t(view.movie_zoom_percent)},
        {"skip_intro", view.skip_intro}});
}
}
