#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include "common/save_history.h"
#include "core/log.h"
namespace logx { void Write(Level,const char*,...) {} }
namespace fs=std::filesystem;
static unsigned checks=0;
static void Check(bool ok,const char* label) {
    ++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}
}
static void Write(const fs::path& path,const std::string& text) {
    fs::create_directories(path.parent_path());std::ofstream file(path,std::ios::binary);file<<text;
    file.close();Check(bool(file),"fixture written");
}
static std::string Read(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};
}
int main() {
    using namespace condemned2;
    char pattern[]="/tmp/c2-history-test.XXXXXX";
    const char* made=mkdtemp(pattern);Check(made,"isolated fixture allocated");
    const fs::path root=made,content=root/"hdd/Content",type=content/"E000000000000001/534507EF/00000001";
    const auto checkpoint=type/"Checkpoint Save";
    Write(checkpoint/".content","Checkpoint Save\nCheckpoint.sav\n");
    Write(checkpoint/"checkpoint.sav","complete checkpoint");
    InitializeSaveHistory(root,content);
    Check(GetSaveHistory().entries.empty(),"no synthetic archive at initialization");
    Check(CaptureSavePackage(checkpoint),"checkpoint archived");
    const auto key=GetSaveHistory().entries.at(0).key,folder=(type/key).string();
    Check(Read(fs::path(folder)/"checkpoint.sav")=="complete checkpoint","archive exact bytes");
    std::string error;
    Check(ValidateHistorySave(key,error),"archive validation");
    Check(!DeleteHistorySave(key,GetSaveHistory().revision-1,error),"stale confirmation rejected");
    Check(!DeleteHistorySave("Checkpoint",GetSaveHistory().revision,error),"live checkpoint never deleted");
    Write(fs::path(folder)/"extra","unrelated");
    Check(!DeleteHistorySave(key,GetSaveHistory().revision,error),"unexpected contents rejected");
    Check(Read(fs::path(folder)/"extra")=="unrelated","unrelated bytes preserved");
    fs::remove(fs::path(folder)/"extra");
    const int locked=open((fs::path(folder)/"checkpoint.sav").c_str(),O_RDONLY);
    Check(locked>=0&&flock(locked,LOCK_SH|LOCK_NB)==0,"archive reader lock");
    Check(!DeleteHistorySave(key,GetSaveHistory().revision,error),"busy archive rejected without deletion");
    close(locked);
    Write(fs::path(folder)/"checkpoint.sav","changed");
    Check(!ValidateHistorySave(key,error)&&!DeleteHistorySave(key,GetSaveHistory().revision,error),"changed payload rejected");
    Write(fs::path(folder)/"checkpoint.sav","complete checkpoint");
    fs::rename(fs::path(folder)/"checkpoint.sav",root/"external");
    fs::create_symlink(root/"external",fs::path(folder)/"checkpoint.sav");
    Check(!DeleteHistorySave(key,GetSaveHistory().revision,error),"symlink payload rejected");
    Check(Read(root/"external")=="complete checkpoint","symlink target preserved");
    fs::remove(fs::path(folder)/"checkpoint.sav");fs::rename(root/"external",fs::path(folder)/"checkpoint.sav");
    fs::rename(folder,root/"redirected");fs::create_directory_symlink(root/"redirected",folder);
    Check(!DeleteHistorySave(key,GetSaveHistory().revision,error),"redirected archive rejected");
    fs::remove(folder);fs::rename(root/"redirected",folder);
    Check(DeleteHistorySave(key,GetSaveHistory().revision,error),"verified archive deleted");
    Check(!fs::exists(folder)&&GetSaveHistory().entries.empty(),"archive removed from disk and list");
    Check(Read(checkpoint/"checkpoint.sav")=="complete checkpoint","live save preserved");
    const int writer=open((checkpoint/"checkpoint.sav").c_str(),O_RDWR);
    Check(writer>=0&&flock(writer,LOCK_EX|LOCK_NB)==0,"live writer lock");
    Check(!CaptureSavePackage(checkpoint),"busy checkpoint not archived");close(writer);
    const auto quick=type/"Quick Save";
    Write(quick/".content","Manual Save\nQuick.sav\n");Write(quick/"checkpoint.sav","manual state");
    Check(CaptureSavePackage(quick)&&GetSaveHistory().entries.at(0).manual,"manual save archived");
    InitializeSaveHistory(root,content);
    Check(GetSaveHistory().entries.size()==1&&GetSaveHistory().entries.at(0).manual,"history survives restart");
    const auto manual_key=GetSaveHistory().entries.at(0).key;
    const auto interrupted=type/(".deleting-"+manual_key);
    fs::rename(type/manual_key,interrupted);
    InitializeSaveHistory(root,content);
    Check(GetSaveHistory().entries.empty(),"interrupted deletion quarantine never appears as a loadable save");
    Check(Read(interrupted/"checkpoint.sav")=="manual state","startup preserves quarantine bytes for recovery");
    fs::rename(interrupted,type/manual_key);
    InitializeSaveHistory(root,content);
    Check(GetSaveHistory().entries.size()==1&&ValidateHistorySave(manual_key,error),"restored complete archive validates normally");
    // Only the mkdtemp directory this test owns is removed.
    fs::remove_all(root);
    std::printf("PASS: %u native save-history assertions\n",checks);
}
