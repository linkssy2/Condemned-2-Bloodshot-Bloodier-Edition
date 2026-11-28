#pragma once
#include "native_gfx.h"
#include <array>
#include <utility>

namespace condemned2 {
class ViewHudDraw {
    gfx::Movie& movie;
    std::vector<std::pair<std::string,gfx::Value>> restore;
    std::array<uint32_t,8> color{};
    uint32_t character = 0, invalidate = 0, release = 0;
    bool Set(const std::string& path, const gfx::Value& value);
    bool Tint(const PPCContext& context, uint32_t rgb);
public:
    ViewHudDraw(const PPCContext& context, gfx::Movie& target);
    ~ViewHudDraw();
    ViewHudDraw(const ViewHudDraw&) = delete;
    ViewHudDraw& operator=(const ViewHudDraw&) = delete;
};
}
