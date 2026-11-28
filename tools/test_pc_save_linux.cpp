#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <unistd.h>
#include <cstdarg>
#include <cerrno>
#include <sys/syscall.h>
#include "app/app.h"
#include "core/log.h"
#include "common/pc_save.h"
namespace fs=std::filesystem;
namespace { fs::path executable;int instance=0;unsigned checks=0;bool fail_publication=false; }
extern "C" long __real_syscall(long, ...);
extern "C" long __wrap_syscall(long number, ...) {
    if(number!=SYS_renameat2)std::abort();
    va_list args;va_start(args,number);
    const int from=va_arg(args,int);const char* source=va_arg(args,const char*);
    const int to=va_arg(args,int);const char* target=va_arg(args,const char*);
    const unsigned flags=va_arg(args,unsigned);va_end(args);
    if(fail_publication){errno=EINVAL;return -1;}
    return __real_syscall(number,from,source,to,target,flags);
}
namespace app {
std::recursive_mutex& UiLock(){static std::recursive_mutex lock;return lock;}
fs::path ExeDir(){return executable;}
int Instance(){return instance;}
}
namespace logx {void Write(Level,const char*,...) {}}
static void Check(bool ok,const char* text){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",text);std::exit(1);}}
int main(){
    using namespace condemned2;
    char name[]="/tmp/c2-save-root.XXXXXX";const char* made=mkdtemp(name);Check(made,"fixture root");
    const fs::path root=made;executable=root/"game été";fs::create_directory(executable);
    fs::path selected;std::string error;const auto portable=executable/"hdd";
    Check(SelectPcSaveDirectory(portable,selected,error)&&selected==portable,"portable Unicode storage");
    const auto content=portable/"hdd/Content";
    Check(GetPcSaveInfo().save_folder==content&&GetPcSaveInfo().backup_folder.empty(),"exact content path");
    {std::ofstream save(content/"fixture.sav");save<<"latest checkpoint";}
    Check(SelectPcSaveDirectory(portable,selected,error),"reopen existing progress");
    fail_publication=true;
    Check(!SelectPcSaveDirectory(portable,selected,error)&&error.find("native Linux filesystem")!=std::string::npos,
          "unsupported atomic save filesystem stops boot with an actionable error");
    const auto probe=portable/(".write-check-"+std::to_string(getpid()));
    Check(!fs::exists(probe),"failed filesystem preflight cleans only its own probe");
    fail_publication=false;
    const auto collision=fs::path(probe.string()+".published");
    {std::ofstream other(collision);other<<"existing file";}
    Check(!SelectPcSaveDirectory(portable,selected,error)&&fs::file_size(collision)==13,
          "publication probe never overwrites or removes a conflicting file");
    fs::remove(collision);
    Check(SelectPcSaveDirectory(portable,selected,error),"save directory remains usable after failed preflight");
    const auto before=fs::file_size(content/"fixture.sav");
    Check(!SelectPcSaveDirectory(root/"outside",selected,error)&&!fs::exists(root/"outside"),"outside rejected before creation");
    fs::rename(content,portable/"redirected");fs::create_directory_symlink(portable/"redirected",content);
    Check(!SelectPcSaveDirectory(portable,selected,error),"redirected content rejected");
    Check(fs::file_size(portable/"redirected/fixture.sav")==before,"redirect target preserved");
    fs::remove(content);fs::rename(portable/"redirected",content);
    instance=2;Check(SelectPcSaveDirectory(executable/"hdd2",selected,error),"second instance isolated");
    Check(!SelectPcSaveDirectory(portable,selected,error),"second instance rejects first storage");
    instance=3;{std::ofstream blocked(executable/"hdd3");blocked<<"not a directory";}
    Check(!SelectPcSaveDirectory(executable/"hdd3",selected,error),"conflicting file retained");
    Check(fs::file_size(content/"fixture.sav")==before,"checkpoint unchanged after failures");
    fs::remove_all(root);
    std::printf("PASS: %u portable-save Linux assertions\n",checks);
}
