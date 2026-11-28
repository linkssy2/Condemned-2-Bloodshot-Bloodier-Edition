#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <cstdio>
#include "kernel/crypto.h"
namespace fs=std::filesystem;
fs::path fixture;
struct Image {std::wstring exe;std::string xex;fs::path config;};
struct Target {const Image* image=nullptr;std::vector<uint8_t> xex;std::string stamp;};
struct GameFiles {std::vector<uint8_t> xex;};
std::wstring failure;
fs::path ExeDir(){return fixture;}
fs::path CodeDll(const Image& image){return fixture/(image.exe+L".dll");}
fs::path StampFile(const Image& image){return fixture/(image.exe+L".stamp");}
bool ReadXex(const GameFiles& game,const char*,std::vector<uint8_t>& out){out=game.xex;return true;}
bool RecordFailure(const std::wstring& value){failure=value;return false;}
#define LOGR(...) ((void)0)
// Generated directly from production source by verify_game_code_stamp.py; no copied implementation.
#include "game_code_stamp_functions.inc"
unsigned checks=0;
void Check(bool value,const char* label){++checks;if(!value){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
void Write(const fs::path& path,const std::string& value){std::ofstream f(path,std::ios::binary|std::ios::trunc);f<<value;Check(bool(f),"fixture write");}
int wmain(int argc,wchar_t** argv){
    Check(argc==2,"fresh fixture path supplied");fixture=argv[1];Check(!fs::exists(fixture),"fixture is isolated");fs::create_directories(fixture);
    Image image{L"Test","default.xex"};GameFiles game{{1,2,3}};std::vector<Image> images{image};std::vector<Target> stale;
    Write(fixture/"Test.exe","hostA");Write(fixture/"Test.dll","old DLL");
    std::string before,after;Check(StampFor(image,game.xex,before),"real executable content stamp");
    const auto timestamp=fs::last_write_time(fixture/"Test.exe");
    fs::last_write_time(fixture/"Test.exe",timestamp-std::chrono::seconds(2));
    Check(StampFor(image,game.xex,after)&&before==after,"timestamp rounding preserves content identity");
    Write(StampFile(image),before+"\n");Check(StaleTargets(game,images,stale)&&stale.empty(),"matching DLL stamp stays ready");
    Write(fixture/"Test.exe","hostB");fs::last_write_time(fixture/"Test.exe",timestamp);
    Check(StampFor(image,game.xex,after)&&before!=after,"changed equal-size executable invalidates stamp");
    Check(StaleTargets(game,images,stale)&&stale.size()==1,"changed executable schedules rebuild");
    fs::remove(fixture/"Test.exe");failure.clear();
    Check(!StaleTargets(game,images,stale)&&!failure.empty(),"missing executable fails instead of treating existing DLL as ready");
    Check(fs::file_size(fixture/"Test.dll")==7,"verification failure preserves old DLL");
    Write(fixture/"Test.exe","");Check(!StaleTargets(game,images,stale),"empty executable fails verification");
    Write(fixture/"Test.exe","hostB");Write(StampFile(image),after+"\n");
    Check(StaleTargets(game,images,stale)&&stale.empty(),"fixed executable retries successfully");
    auto changed=game;changed.xex.push_back(4);Check(StaleTargets(changed,images,stale)&&stale.size()==1,"changed original XEX still invalidates stamp");
    std::printf("PASS: %u production game-code stamp checks\n",checks);
}
