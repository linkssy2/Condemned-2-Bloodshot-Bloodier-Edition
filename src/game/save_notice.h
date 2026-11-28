#pragma once
#include "native_gfx.h"
#include <utility>

namespace condemned2 {
class SaveNoticeDraw {
    gfx::Movie& movie;
    std::vector<std::pair<std::string,gfx::Value>> restore;
    bool Object(const std::string& path);
    bool VisibleClip(const std::string& path);
    void Rewrite(const std::string& field);
    void Dialogs(const std::string& owner);
public:
    explicit SaveNoticeDraw(gfx::Movie& target);
    ~SaveNoticeDraw();
    SaveNoticeDraw(const SaveNoticeDraw&) = delete;
    SaveNoticeDraw& operator=(const SaveNoticeDraw&) = delete;
};
}
