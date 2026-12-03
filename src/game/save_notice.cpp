#include "save_notice.h"
#include "text_language.h"
#include "common/ui_text.h"

namespace condemned2 {
bool SaveNoticeDraw::Object(const std::string& path) {
    gfx::Value value;
    return movie.Get(path,value)&&value.type==4;
}
bool SaveNoticeDraw::VisibleClip(const std::string& path) {
    return movie.LiveClip(path)&&movie.Visible(path);
}
void SaveNoticeDraw::Rewrite(const std::string& field) {
    if(!Object(field))return;
    std::string text;
    if(!movie.Text(field+".text",text))return;
    constexpr const char* original="Saving content. Please don't turn off your console.";
    // Match only the checkpoint notice; preserve unrelated dialogs verbatim.
    if(text!=original&&text!="#IDS_CHECKPOINT_SAVE"&&text!=movie.Localize("#IDS_CHECKPOINT_SAVE"))return;
    const std::string property=field+".text";
    if(movie.Set(property,gfx::Value::String(UiText("Saving content. Please don't turn off your PC.",NativeTextLanguage()))))
        restore.emplace_back(property,gfx::Value::String(text));
}
void SaveNoticeDraw::Dialogs(const std::string& owner) {
    if(!Object(owner)||!VisibleClip(owner+".m_RootObject"))return;
    const std::string unconfigured=owner+".m_RootObject.as_dialog";
    std::string text;
    if(VisibleClip(unconfigured)&&movie.Text(unconfigured+".txt.text",text)&&text=="<generic dialog>") {
        // Native init skips dialog clearing while a native message box is up.
        // A rebuilt prompt container can retain this untouched AS template;
        // HideMessageBox later clears only its separate native dialog sibling.
        bool untouched=true;
        for(const char* name:{"down_mid_prompt","down_prompt","right_prompt","upper_prompt","lower_prompt","right_mid_prompt"})
            untouched=untouched&&VisibleClip(unconfigured+"."+name);
        if(untouched)movie.Set(unconfigured+"._visible",gfx::Value::Bool(false));
    }
    for(const char* name:{"dialog","as_dialog"}) {
        const std::string dialog=owner+".m_RootObject."+name;
        if(VisibleClip(dialog))Rewrite(dialog+".txt");
    }
}
SaveNoticeDraw::SaveNoticeDraw(gfx::Movie& target):movie(target) {
    if(!movie)return;
    Dialogs("_root.c_Prompts");
    if(!Object("_root.player"))return;
    Dialogs("_root.player.c_Prompts");
    const std::string hud="_root.player.c_PlayerHUD";
    if(VisibleClip(hud)&&VisibleClip(hud+".m_SaveRoot")&&VisibleClip(hud+".m_SaveRoot.savingMsg"))
        Rewrite(hud+".m_SaveRoot.savingMsg.savingText");
}
SaveNoticeDraw::~SaveNoticeDraw() {
    for(auto it=restore.rbegin();it!=restore.rend();++it)movie.Set(it->first,it->second);
}
}
