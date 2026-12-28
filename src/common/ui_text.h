#pragma once
#include "app/app.h"
#include <string_view>
#include <fstream>
#include <map>
#include <string>

namespace condemned2 {
struct UiTranslation { const char *english, *spanish, *french, *italian; };
inline constexpr UiTranslation kUiTranslations[]{
#include "ui_text.inc"
};
// Translate display text only. Widget IDs, binding tokens and saved values stay stable.
inline const char* UiText(const char* text, uint32_t language) {
    if (!text) return text;
    if (language == app::kEnglish) {
        if (!app::RussianInstalled()) return text;
        // Keys and translations are NUL-delimited so line breaks and format strings survive.
        static const auto russian = [] {
            std::map<std::string, std::string, std::less<>> result;
            std::ifstream input(app::RussianPack() / "ui.bin", std::ios::binary);
            std::string key, value;
            while (std::getline(input, key, '\0') && std::getline(input, value, '\0'))
                result.emplace(key, value);
            return result;
        }();
        const auto found = russian.find(text);
        return found != russian.end() ? found->second.c_str() : text;
    }
    for (const auto& row : kUiTranslations) if (std::string_view(text) == row.english) {
        switch (language) {
        case app::kSpanish: return row.spanish;
        case app::kFrench: return row.french;
        case app::kItalian: return row.italian;
        default: return text;
        }
    }
    return text;
}
inline const char* UiText(const char* text) { return UiText(text, app::ResolveLanguage(app::Get().language)); }
inline std::string UiDisplayText(std::string_view text,uint32_t language) {
    std::string source(text);const char* exact=UiText(source.c_str(),language);
    if(exact!=source.c_str()||(language==app::kEnglish && !app::RussianInstalled()))return exact;
    // Only catalogued templates interpolate. Account names and error details remain verbatim.
    for(const auto& row:kUiTranslations){
        const std::string_view pattern(row.english);const auto split=pattern.find("{}");
        if(split==pattern.npos)continue;
        const auto prefix=pattern.substr(0,split),suffix=pattern.substr(split+2);
        if(text.size()<prefix.size()+suffix.size()||!text.starts_with(prefix)||!text.ends_with(suffix))continue;
        std::string translated=UiText(row.english,language);const auto place=translated.find("{}");
        if(place!=translated.npos)translated.replace(place,2,text.substr(prefix.size(),text.size()-prefix.size()-suffix.size()));
        return translated;
    }
    return source;
}
inline std::string UiDisplayText(std::string_view text) { return UiDisplayText(text,app::ResolveLanguage(app::Get().language)); }
}
