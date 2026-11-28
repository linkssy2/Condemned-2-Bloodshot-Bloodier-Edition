#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <cstdio>
#include <cstdlib>
#include "kernel/kernel.h"
#include "common/save_history.h"
#include "game/save_storage.h"
namespace logx {void Write(Level,const char*,...) {}}
namespace {
namespace fs=std::filesystem;unsigned checks=0;std::map<std::pair<kernel::Library,uint32_t>,kernel::ExportFn> exports;
fs::path package;uint32_t next_handle=10;bool fail_write=false,damage_close=false,async_content=false;uint64_t file_position=0;
void Check(bool value,const char* text){++checks;if(!value){std::fprintf(stderr,"FAIL %u: %s\n",checks,text);std::exit(1);}}
void String(uint32_t at,const std::string& text){std::memcpy(kernel::HostPtr(at),text.c_str(),text.size()+1);}
void Write(const fs::path& at,const std::string& text){fs::create_directories(at.parent_path());std::ofstream f(at,std::ios::binary);f<<text;f.close();Check(bool(f),"fixture file written");}
}
namespace kernel {
uint8_t* g_base=nullptr;
void RegisterExport(Library lib,uint32_t ordinal,ExportFn fn){exports[{lib,ordinal}]=fn;}
ExportFn FindExport(Library lib,uint32_t ordinal){return exports[{lib,ordinal}];}
std::string ReadCString(uint32_t at,size_t max){std::string result;for(size_t i=0;at&&i<max&&g_base[at+i];++i)result+=char(g_base[at+i]);return result;}
std::string ReadAnsiString(uint32_t at){return at?std::string(static_cast<char*>(HostPtr(R32(at+4))),R16(at)):std::string{};}
std::string ResolvePath(const std::string& name,uint32_t){return (name.ends_with(":")?package:package/"checkpoint.sav").string();}
}
namespace mem {bool IsCommitted(uint32_t at){return at<0x100000;}}
namespace {
void Content(PPCContext& ctx,uint8_t*){kernel::Args a{ctx};if(async_content){kernel::W32(0x3900,0);ctx.r[3]=997;}else ctx.r[3]=0;}
void FileOpen(PPCContext& ctx,uint8_t*){kernel::W32(uint32_t(ctx.r[3]),next_handle++);file_position=0;ctx.r[3]=0;}
void FileWrite(PPCContext& ctx,uint8_t*){
    kernel::Args a{ctx};const auto size=a[6],buffer=a[5],status=a[4],offset=a[7];
    uint64_t position=offset&&int64_t(kernel::R64(offset))>=0?kernel::R64(offset):file_position;
    std::fstream file(package/"checkpoint.sav",std::ios::binary|std::ios::in|std::ios::out);file.seekp(position);
    const auto actual=fail_write?size/2:size;file.write(static_cast<char*>(kernel::HostPtr(buffer)),actual);file.close();
    file_position=position+actual;kernel::W32(status,fail_write?0xC000007F:0);kernel::W32(status+4,actual);ctx.r[3]=fail_write?0xC000007F:0;
}
void FileQuery(PPCContext& ctx,uint8_t*){kernel::Args a{ctx};Check(a[4]==14,"observer queries original file-position class");kernel::W64(a[2],file_position);kernel::W32(a[1],0);ctx.r[3]=0;}
void FileClose(PPCContext& ctx,uint8_t*){if(damage_close)Write(package/"checkpoint.sav","broken flush");ctx.r[3]=0;}
void ContentClose(PPCContext& ctx,uint8_t*){if(async_content){kernel::W32(0x3900,0);ctx.r[3]=997;}else ctx.r[3]=0;}
PPCContext Context(){PPCContext ctx{};ctx.r[1]=0x90000;return ctx;}
void Call(kernel::Library library,uint32_t ordinal,PPCContext& ctx){kernel::FindExport(library,ordinal)(ctx,kernel::g_base);}
uint32_t Begin(const std::string& key="Checkpoint"){
    Write(package/".content",key+" Save\n"+key+".sav\n");Write(package/"checkpoint.sav","");
    String(0x1000,"save");String(0x2108,key+".sav");
    auto content=Context();content.r[3]=0;content.r[4]=0x1000;content.r[5]=0x2000;content.r[6]=2;content.r[9]=0x3900;
    Call(kernel::Library::Xam,0x258,content);Check(content.r[3]==(async_content?997:0),"original content result preserved");
    String(0x4000,"save:\\checkpoint.sav");kernel::W16(0x4100,20);kernel::W32(0x4104,0x4000);kernel::W32(0x4200,0);kernel::W32(0x4204,0x4100);
    auto open=Context();open.r[3]=0x4300;open.r[5]=0x4200;Call(kernel::Library::Kernel,0xD2,open);return kernel::R32(0x4300);
}
void SaveWrite(uint32_t handle,const std::string& bytes,int64_t offset=-1){
    String(0x5000,bytes);kernel::W64(0x6000,uint64_t(offset));
    auto ctx=Context();ctx.r[3]=handle;ctx.r[7]=0x6100;ctx.r[8]=0x5000;ctx.r[9]=bytes.size();ctx.r[10]=0x6000;
    std::array<uint8_t,32> stack{};std::memset(kernel::HostPtr(0x90000-0x80),0xA5,32);std::memcpy(stack.data(),kernel::HostPtr(0x90000-0x80),32);
    Call(kernel::Library::Kernel,0xFF,ctx);Check(ctx.r[3]==(fail_write?0xC000007F:0),"original write status preserved");
    Check(!std::memcmp(stack.data(),kernel::HostPtr(0x90000-0x80),32),"position query restores guest scratch bytes");
}
void Close(uint32_t handle,bool close_first=true){
    if(close_first){auto ctx=Context();ctx.r[3]=handle;Call(kernel::Library::Kernel,0xCF,ctx);}
    auto ctx=Context();ctx.r[3]=0x1000;ctx.r[4]=0x3900;Call(kernel::Library::Xam,0x25A,ctx);
}
}
int main(){
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));Check(kernel::g_base!=nullptr,"guest fixture allocated");
    const auto root=fs::absolute("evidence")/("save-storage-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    const auto content=root/"hdd"/"Content";package=content/"E000000000000001"/"534507EF"/"00000001"/"CheckPoint Save";
    fs::create_directories(package);condemned2::InitializeSaveHistory(root,content);
    for(auto ordinal:{0x258u,0x259u})kernel::RegisterExport(kernel::Library::Xam,ordinal,Content);
    kernel::RegisterExport(kernel::Library::Xam,0x25A,ContentClose);
    for(auto ordinal:{0xD2u,0xDFu})kernel::RegisterExport(kernel::Library::Kernel,ordinal,FileOpen);
    for(auto ordinal:{0xFFu,0x100u})kernel::RegisterExport(kernel::Library::Kernel,ordinal,FileWrite);
    kernel::RegisterExport(kernel::Library::Kernel,0xCF,FileClose);kernel::RegisterExport(kernel::Library::Kernel,0xE8,FileQuery);
    condemned2::InstallSaveStorageObservers();condemned2::InstallSaveStorageObservers();
    auto handle=Begin();SaveWrite(handle,"complete native checkpoint");Check(condemned2::GetSaveHistory().entries.empty(),"writes not archived before completed close");Close(handle);
    Check(condemned2::GetSaveHistory().entries.size()==1,"completed write-close package archived exactly once");
    handle=Begin();SaveWrite(handle,"abcdefgh");file_position=2;SaveWrite(handle,"XYZ");Close(handle);
    Check(condemned2::GetSaveHistory().entries.size()==2,"read/seek cursor and overlapping rewrite verified correctly");
    handle=Begin();fail_write=true;SaveWrite(handle,"partial save");fail_write=false;Close(handle);
    Check(condemned2::GetSaveHistory().entries.size()==2,"native short/failed write cannot publish history");
    handle=Begin();SaveWrite(handle,"buffered save");damage_close=true;Close(handle);damage_close=false;
    Check(condemned2::GetSaveHistory().entries.size()==2,"unreported native flush damage cannot publish history");
    handle=Begin();SaveWrite(handle,"open file");Close(handle,false);Check(condemned2::GetSaveHistory().entries.size()==2,"package closed with outstanding file cannot publish history");
    auto close=Context();close.r[3]=handle;Call(kernel::Library::Kernel,0xCF,close);
    async_content=true;handle=Begin("Quick");SaveWrite(handle,"manual native current world");Close(handle);async_content=false;
    auto state=condemned2::GetSaveHistory();Check(state.entries.size()==3&&state.entries.front().manual,"completed overlapped content operation archives manual save");
    handle=Begin();Close(handle);Check(condemned2::GetSaveHistory().entries.size()==3,"read-only package close adds no invented checkpoint");
    std::printf("PASS: %u native save storage observer checks; fixtures %s\n",checks,root.string().c_str());
}
