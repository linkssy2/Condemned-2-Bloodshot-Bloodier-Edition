#pragma once
#include <cstdint>
namespace condemned2::gfx { class Movie; }
namespace condemned2 {
class MainMenuAvailabilityDraw {
    gfx::Movie& movie;
    bool restore_filters = false;
public:
    explicit MainMenuAvailabilityDraw(gfx::Movie& movie);
    ~MainMenuAvailabilityDraw();
    MainMenuAvailabilityDraw(const MainMenuAvailabilityDraw&) = delete;
    MainMenuAvailabilityDraw& operator=(const MainMenuAvailabilityDraw&) = delete;
};
void UpdateMainMenuAvailability(gfx::Movie& movie);
bool HandleUnavailableMainMenuKey(gfx::Movie& movie, uint32_t key);
}
