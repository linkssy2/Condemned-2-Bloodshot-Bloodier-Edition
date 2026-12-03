#include "../src/common/ui_text.h"
#include "../third_party/rexliveless/src/guide_common.h"
#include <cstdio>
#include <cstdlib>
#include <regex>
#include <set>
#include <vector>
namespace app {
Settings& Get(){static Settings settings;return settings;}
uint32_t ResolveLanguage(uint32_t value){return value?value:kEnglish;}
}
namespace rexglue_guide::ui {
std::string Translate(std::string_view text){return condemned2::UiDisplayText(text);}
}
namespace {
unsigned checks;
void Check(bool okay,const char* what){++checks;if(!okay){std::fprintf(stderr,"FAIL: %s\n",what);std::exit(1);}}
std::vector<std::string> Formats(const char* text){
    const std::string s=text;const std::regex pattern("%%|%[-+ #0]*[0-9]*(?:\\.[0-9]+)?(?:ll|l|z)?[a-zA-Z]");
    std::vector<std::string> result;
    for(auto i=std::sregex_iterator(s.begin(),s.end(),pattern);i!=std::sregex_iterator();++i)result.push_back(i->str());
    return result;
}
}
int main(){
    using namespace condemned2;
    std::set<std::string> unique;
    for(const auto& row:kUiTranslations){
        Check(unique.insert(row.english).second,"unique source caption");
        const auto formats=Formats(row.english);
        for(const auto& choice: {std::pair{app::kSpanish,row.spanish},std::pair{app::kFrench,row.french},std::pair{app::kItalian,row.italian}}){
            Check(choice.second&&*choice.second,"nonempty translation");
            Check(Formats(choice.second)==formats,"format argument types and ordering preserved");
            Check((std::string(choice.second).find("{}")!=std::string::npos)==(std::string(row.english).find("{}")!=std::string::npos),"display templates preserve their value slot");
            app::Get().language=choice.first;
            Check(std::string(UiText(row.english))==choice.second,"display language follows applied preference");
        }
        Check(std::string(UiText(row.english,app::kEnglish))==row.english,"English original preserved");
    }
    for(auto language:{app::kEnglish,app::kSpanish,app::kFrench,app::kItalian}){
        for(const char* token:{"Enter","Esc","E","PS_Cross","Switch_A","###value","2560 x 1440","Vulkan"})
            Check(std::string(UiText(token,language))==token,"control tokens, APIs and numeric values unchanged");
    }
    Check(std::string(UiText("Apply",app::kGerman))=="Apply","unsupported language keeps English");
    Check(UiDisplayText("Message to Player%123",app::kSpanish)=="Mensaje para Player%123","Guide translates its caption but preserves the account name");
    Check(UiDisplayText("Delete Test for everyone using it?",app::kFrench)=="Supprimer Test pour tous ses utilisateurs ?","Guide confirmation template preserves its subject");
    Check(UiDisplayText("Version 0.4 — checking GitHub releases…",app::kItalian)=="Versione 0.4 — ricerca versioni su GitHub…","specific template wins over version prefix");
    const auto now=int64_t(std::time(nullptr));
    for(auto language:{app::kEnglish,app::kSpanish,app::kFrench,app::kItalian}){
        app::Get().language=language;
        for(auto [age,text]:{std::pair<int64_t,const char*>{0,"just now"},{70,"1 minute ago"},{130,"2 minutes ago"},{3700,"1 hour ago"},{7300,"2 hours ago"},{86500,"1 day ago"},{172900,"2 days ago"}}){
            const auto translated=rexglue_guide::TimeAgo(now-age);
            Check(translated==UiDisplayText(text,language),"Guide time text uses selected language");
            Check(UiDisplayText("Last seen "+translated,language)==UiDisplayText("Last seen {}",language).replace(UiDisplayText("Last seen {}",language).find("{}"),2,translated),"Guide status preserves translated time");
        }
        Check(rexglue_guide::TimeAgo(now+60)==UiDisplayText("just now",language),"future timestamp clamps to just now");
    }
    std::printf("PASS %u UI translation checks; %zu captions in three languages\n",checks,unique.size());
}
