#pragma once
#include "ui_text.h"
#include <imgui.h>
#include <algorithm>

namespace condemned2::localized_ui {
inline const char* Argument(const char* value) { return UiText(value); }
template<class T> const T& Argument(const T& value) { return value; }
inline std::string Literal(const char* text) {
    std::string result=UiDisplayText(text);
    for(size_t pos=0;(pos=result.find("%%",pos))!=std::string::npos;++pos)result.erase(pos,1);
    return result;
}
inline void Text(const char* text) { const auto value=Literal(text); ImGui::TextUnformatted(value.c_str()); }
inline void TextWrapped(const char* text) { const auto value=Literal(text); ImGui::TextWrapped("%s",value.c_str()); }
template<class... Args> void Text(const char* format, Args... args) {
    ImGui::Text(UiText(format), Argument(args)...);
}
template<class... Args> void TextWrapped(const char* format, Args... args) {
    ImGui::TextWrapped(UiText(format), Argument(args)...);
}
inline void TextUnformatted(const char* text) { const auto value=UiDisplayText(text);ImGui::TextUnformatted(value.c_str()); }
// Keep the original widget identity and hit area when only its caption changes.
inline bool Button(const char* label, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0,0,0,0));
    const bool pressed=ImGui::Button(label,size);
    ImGui::PopStyleColor();
    const auto lo=ImGui::GetItemRectMin(),hi=ImGui::GetItemRectMax();
    const char* text=UiText(label);
    auto* font=ImGui::GetFont();float height=ImGui::GetFontSize();
    auto extent=font->CalcTextSizeA(height,10000,0,text);
    if(extent.x>hi.x-lo.x-16) {height*=std::max(1.f,hi.x-lo.x-16)/extent.x;extent=font->CalcTextSizeA(height,10000,0,text);}
    ImGui::GetWindowDrawList()->AddText(font,height,{lo.x+(hi.x-lo.x-extent.x)*.5f,lo.y+(hi.y-lo.y-extent.y)*.5f},
                                      ImGui::GetColorU32(ImGuiCol_Text),text);
    return pressed;
}
inline bool Checkbox(const char* label, bool* value) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0,0,0,0));
    const bool changed=ImGui::Checkbox(label,value);
    ImGui::PopStyleColor();
    const auto lo=ImGui::GetItemRectMin();
    ImGui::GetWindowDrawList()->AddText({lo.x+ImGui::GetFrameHeight()+ImGui::GetStyle().ItemInnerSpacing.x,
                                       lo.y+ImGui::GetStyle().FramePadding.y},ImGui::GetColorU32(ImGuiCol_Text),UiText(label));
    return changed;
}
}
