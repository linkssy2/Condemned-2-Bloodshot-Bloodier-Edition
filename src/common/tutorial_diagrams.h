#pragma once
#include <string_view>

namespace condemned2::tutorial {
// Each lesson has its own controller placement. Coordinates are local to
// tutorial_m_cont, whose origin is the bottom centre of the tutorial screen.
struct Diagram {
    unsigned frame, shape;
    int left, top, width;
    const char *playstation, *nintendo;
};
inline constexpr Diagram diagrams[] = {
    {  6, 101, -376, -355, 380, "PS_PadBlock",    "Switch_PadBlock"    },
    { 11, 102, -376, -361, 380, "PS_PadPunch",    "Switch_PadPunch"    },
    { 36, 104, -346, -347, 404, "PS_PadResponse", "Switch_PadResponse" },
    {145, 115, -256, -315, 253, "PS_PadHook",     "Switch_PadHook"     },
    {155, 116, -252, -333, 310, "PS_PadAim",      "Switch_PadAim"      },
    {165, 117, -252, -325, 310, "PS_PadShoot",    "Switch_PadShoot"    },
    {215, 122, -185, -324, 370, "PS_PadWalk",     "Switch_PadWalk"     },
};
inline const Diagram* FindDiagram(std::string_view token) {
    for(const auto& diagram:diagrams)
        if(token==diagram.playstation||token==diagram.nintendo)return &diagram;
    return nullptr;
}
}
