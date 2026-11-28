#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "common/save_history.h"
#include "core/log.h"
namespace logx {void Write(Level,const char*,...) {}}
namespace {
namespace fs=std::filesystem;unsigned checks=0;
void Check(bool condition,const char* text){++checks;if(!condition){std::fprintf(stderr,"FAIL %u: %s\n",checks,text);std::exit(1);}}
void Write(const fs::path& path,const std::string& data){fs::create_directories(path.parent_path());std::ofstream file(path,std::ios::binary);file<<data;file.close();Check(bool(file),"fixture write completed");}
std::string Read(const fs::path& path){std::ifstream file(path,std::ios::binary);return {std::istreambuf_iterator<char>(file),{}};}
void Package(const fs::path& path,const std::string& key,const std::string& data){Write(path/".content",key+" Save\n"+key+".sav\n");Write(path/"checkpoint.sav",data);}
bool Junction(const fs::path& link,const fs::path& target,DWORD& error){
    // A junction needs no symlink privilege. Both ends are inside this test's
    // unique evidence directory; never redirect or remove a real save path.
    const std::wstring substitute=L"\\??\\"+fs::absolute(target).wstring(),print=fs::absolute(target).wstring();
    struct Mount {DWORD tag;WORD length,reserved,sub_offset,sub_length,print_offset,print_length;};
    std::vector<uint8_t> bytes(sizeof(Mount)+(substitute.size()+print.size()+2)*sizeof(wchar_t));
    auto* mount=reinterpret_cast<Mount*>(bytes.data());
    *mount={IO_REPARSE_TAG_MOUNT_POINT,WORD(bytes.size()-8),0,0,WORD(substitute.size()*2),WORD((substitute.size()+1)*2),WORD(print.size()*2)};
    std::memcpy(bytes.data()+sizeof(Mount),substitute.c_str(),(substitute.size()+1)*2);
    std::memcpy(bytes.data()+sizeof(Mount)+mount->print_offset,print.c_str(),(print.size()+1)*2);
    Check(fs::create_directory(link),"isolated junction directory created");
    HANDLE handle=CreateFileW(link.c_str(),GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    DWORD written=0;
    const bool ok=handle!=INVALID_HANDLE_VALUE&&DeviceIoControl(handle,FSCTL_SET_REPARSE_POINT,bytes.data(),DWORD(bytes.size()),nullptr,0,&written,nullptr);
    error=ok?ERROR_SUCCESS:GetLastError();
    if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);
    if(!ok)Check(RemoveDirectoryW(link.c_str())!=FALSE,"unsupported junction fixture removed without recursion");
    return ok;
}
void ReparseUnavailable(const char* kind,DWORD error){
    Check(error==ERROR_PRIVILEGE_NOT_HELD||error==ERROR_NOT_SUPPORTED||error==ERROR_INVALID_FUNCTION||error==ERROR_ACCESS_DENIED,
          "reparse fixture failed only for an explicitly unsupported privilege/filesystem case");
    std::printf("SKIP: %s fixture unsupported (Win32 %lu)\n",kind,error);
}
}
int main(){
    using namespace condemned2;
    const fs::path root=fs::absolute("evidence")/("save-history-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    const auto content=root/"hdd"/"Content",type=content/"E000000000000001"/"534507EF"/"00000001";
    const auto checkpoint=type/"CheckPoint Save",quick=type/"Quick Save",settings=type/"User Settings";
    fs::create_directories(type);InitializeSaveHistory(root,content);Check(GetSaveHistory().entries.empty(),"empty history starts without invented saves");
    Package(checkpoint,"Checkpoint","first complete world");Package(settings,"User Settings","brightness and progression");
    InitializeSaveHistory(root,content);Check(GetSaveHistory().entries.empty(),"boot does not claim unobserved native files are complete");
    Check(CaptureSavePackage(checkpoint),"completed native checkpoint archived");auto state=GetSaveHistory();Check(state.entries.size()==1,"completed transaction published");
    const auto first=state.entries[0].key;Check(first.starts_with("C2C")&&!state.entries[0].manual,"checkpoint kind and opaque native key");
    std::string error;Check(ValidateHistorySave(first,error)&&error.empty(),"archived checkpoint validates exact stored content");
    Check(Read(type/first/"checkpoint.sav")=="first complete world","archived world bytes exact");
    Check(Read(checkpoint/"checkpoint.sav")=="first complete world"&&Read(settings/"checkpoint.sav")=="brightness and progression","boot preserves active checkpoint and settings");
    InitializeSaveHistory(root,content);Check(GetSaveHistory().entries.size()==1,"relaunch does not duplicate seeded latest save");
    Check(CaptureSavePackage(checkpoint),"second successful checkpoint transaction archived");
    Check(GetSaveHistory().entries.size()==2,"distinct checkpoint transactions retained even with identical payload");
    Write(checkpoint/"checkpoint.sav","second complete world");Check(CaptureSavePackage(checkpoint),"new checkpoint captured");
    Check(GetSaveHistory().entries.size()==3&&Read(type/first/"checkpoint.sav")=="first complete world","advancing checkpoint preserves all older worlds");
    Package(quick,"Quick","current manual world");Check(CaptureSavePackage(quick),"manual current-world native save archived");
    auto manual=GetSaveHistory().entries.front();Check(manual.manual&&manual.key.starts_with("C2M"),"manual history distinguished from automatic checkpoints");
    Check(CaptureSavePackage(settings)&&GetSaveHistory().entries.size()==4,"settings packages never archived as playable states");
    Check(!ValidateHistorySave("../../checkpoint",error),"foreign identity cannot load a filesystem path");
    Write(type/manual.key/"checkpoint.sav","corrupt");Check(!ValidateHistorySave(manual.key,error)&&!error.empty(),"corrupt save blocked before native load");
    InitializeSaveHistory(root,content);Check(GetSaveHistory().entries.size()==3,"corrupt archive omitted without silently reseeding unverified native file");
    Check(ValidateHistorySave(first,error),"unrelated older checkpoint remains loadable");
    Write(checkpoint/"checkpoint.sav","");const auto count=GetSaveHistory().entries.size();Check(!CaptureSavePackage(checkpoint)&&GetSaveHistory().entries.size()==count,"empty native save never published");
    Write(checkpoint/"checkpoint.sav","third world");
    HANDLE busy=CreateFileW((checkpoint/"checkpoint.sav").c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    Check(busy!=INVALID_HANDLE_VALUE,"writer lock acquired");Check(!CaptureSavePackage(checkpoint)&&GetSaveHistory().entries.size()==count,"active writer prevents history publication");CloseHandle(busy);
    Check(CaptureSavePackage(checkpoint),"retry after writer releases succeeds");
    const auto outside=root/"outside";Package(outside,"Checkpoint","not title data");Check(!CaptureSavePackage(outside),"outside-content source rejected");
    const auto pending=root/"save-history-pending";
    fs::path failed_stage=root/"stage-disabled";fs::rename(pending,failed_stage);Write(pending,"blocked directory");
    const auto before_failure=GetSaveHistory().entries.size();Write(checkpoint/"checkpoint.sav","native survives archive failure");
    Check(!CaptureSavePackage(checkpoint)&&GetSaveHistory().entries.size()==before_failure,"archive creation failure adds no partial entry");
    Check(Read(checkpoint/"checkpoint.sav")=="native survives archive failure"&&Read(settings/"checkpoint.sav")=="brightness and progression","archive failure preserves native progress/settings");
    fs::remove(pending);fs::rename(failed_stage,pending);Check(CaptureSavePackage(checkpoint),"archive storage recovery works without resetting history");
    const auto saved=GetSaveHistory().entries;
    InitializeSaveHistory(root,content);Check(GetSaveHistory().entries.size()==saved.size(),"all complete history entries survive relaunch");
    for(const auto& entry:GetSaveHistory().entries)Check(ValidateHistorySave(entry.key,error),"every published entry remains independently loadable");
    auto delete_revision=GetSaveHistory().revision;
    for(const std::string& key:std::vector<std::string>{"Checkpoint","Quick","Profile.ltp","../User Settings",std::string(19,'A')})
        Check(!DeleteHistorySave(key,delete_revision,error),"only recorded archive identities can be deleted");
    Check(!DeleteHistorySave(first,delete_revision-1,error)&&fs::exists(type/first/"checkpoint.sav"),"stale confirmation cannot delete a valid archive");
    const auto victim=GetSaveHistory().entries.back().key;const auto folder=type/victim;
    const auto original_bytes=Read(folder/"checkpoint.sav"),original_meta=Read(folder/"history.toml"),original_content=Read(folder/".content");
    Write(folder/"checkpoint.sav","replaced after selection");
    Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error)&&Read(folder/"checkpoint.sav")=="replaced after selection","changed on-disk data is preserved and deletion fails closed");
    Write(folder/"checkpoint.sav",original_bytes);
    Write(folder/"extra.txt","unrelated file");
    Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error)&&Read(folder/"extra.txt")=="unrelated file","unexpected archive contents are never recursively deleted");
    fs::remove(folder/"extra.txt");
    HANDLE reader=CreateFileW((folder/"checkpoint.sav").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    Check(reader!=INVALID_HANDLE_VALUE,"fixture keeps selected archive in use");
    Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error)&&fs::exists(folder/"history.toml"),"an in-use archive fails without partial deletion");CloseHandle(reader);
    Check(SetFileAttributesW((folder/"history.toml").c_str(),FILE_ATTRIBUTE_READONLY)!=FALSE,"fixture protects last file to exercise deletion rollback");
    Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error),"failed final deletion mark rolls back earlier marks");
    Check(Read(folder/"checkpoint.sav")==original_bytes&&Read(folder/"history.toml")==original_meta&&Read(folder/".content")==original_content,
          "rollback preserves all three files after a partial marking failure");
    Check(SetFileAttributesW((folder/"history.toml").c_str(),FILE_ATTRIBUTE_NORMAL)!=FALSE,"fixture restores permission for retry");
    const auto redirected=root/"redirected-outside-content",sentinel=redirected/"sentinel.txt";
    Write(sentinel,"outside content sentinel");
    const auto preserved=[&](const fs::path& archive){return Read(archive/"checkpoint.sav")==original_bytes&&
        Read(archive/"history.toml")==original_meta&&Read(archive/".content")==original_content&&Read(sentinel)=="outside content sentinel";};
    const auto redirected_archive=redirected/"archive";
    fs::rename(folder,redirected_archive);DWORD reparse_error=0;
    if(Junction(folder,redirected_archive,reparse_error)){
        Check((GetFileAttributesW(folder.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)!=0,"archive fixture is an actual directory reparse point");
        Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error)&&!error.empty(),"redirected archive folder is rejected");
        Check(preserved(redirected_archive),"archive junction rejection preserves all outside data and sentinel");
        Check(RemoveDirectoryW(folder.c_str())!=FALSE,"remove only the isolated archive junction");
    }else ReparseUnavailable("archive junction",reparse_error);
    fs::rename(redirected_archive,folder);
    Check(ValidateHistorySave(victim,error),"archive remains valid after redirected folder rejection");

    const auto payload=folder/"checkpoint.sav",redirected_payload=redirected/"payload.sav";
    fs::rename(payload,redirected_payload);
    bool linked=CreateSymbolicLinkW(payload.c_str(),redirected_payload.c_str(),0x2)!=FALSE;
    reparse_error=linked?ERROR_SUCCESS:GetLastError();
    if(!linked&&reparse_error==ERROR_INVALID_PARAMETER){
        linked=CreateSymbolicLinkW(payload.c_str(),redirected_payload.c_str(),0)!=FALSE;
        reparse_error=linked?ERROR_SUCCESS:GetLastError();
    }
    if(linked){
        Check((GetFileAttributesW(payload.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)!=0,"payload fixture is an actual file reparse point");
        Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error)&&!error.empty(),"redirected archive payload is rejected");
        Check(Read(redirected_payload)==original_bytes&&Read(folder/"history.toml")==original_meta&&
              Read(folder/".content")==original_content&&Read(sentinel)=="outside content sentinel",
              "payload link rejection preserves target bytes, companion files and outside sentinel");
        Check(DeleteFileW(payload.c_str())!=FALSE,"remove only the isolated payload link");
    }else ReparseUnavailable("payload symlink",reparse_error);
    fs::rename(redirected_payload,payload);
    Check(ValidateHistorySave(victim,error),"archive remains valid after redirected payload rejection");

    const auto redirected_type=redirected/"type";
    fs::rename(type,redirected_type);
    if(Junction(type,redirected_type,reparse_error)){
        Check((GetFileAttributesW(type.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)!=0,"archive ancestor fixture is an actual directory reparse point");
        Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error)&&!error.empty(),"redirected archive ancestor is rejected");
        Check(preserved(redirected_type/victim)&&Read(redirected_type/"User Settings"/"checkpoint.sav")=="brightness and progression",
              "ancestor junction rejection preserves selected archive, profile and outside sentinel");
        Check(RemoveDirectoryW(type.c_str())!=FALSE,"remove only the isolated ancestor junction");
    }else ReparseUnavailable("ancestor junction",reparse_error);
    fs::rename(redirected_type,type);
    Check(ValidateHistorySave(victim,error),"archive remains valid after redirected ancestor rejection");
    const auto survivors=GetSaveHistory().entries.size();
    Check(DeleteHistorySave(victim,GetSaveHistory().revision,error)&&error.empty()&&!fs::exists(folder)&&GetSaveHistory().entries.size()==survivors-1,
          "confirmed archived checkpoint deletion removes only its package and updates history");
    Check(!DeleteHistorySave(victim,GetSaveHistory().revision,error),"repeat deletion cannot target a replacement or another package");
    Check(CaptureSavePackage(quick),"new manual fixture available for deletion");
    const auto manual_delete=GetSaveHistory().entries.front().key;
    Check(DeleteHistorySave(manual_delete,GetSaveHistory().revision,error)&&!fs::exists(type/manual_delete),"manual archive uses the same verified deletion path");
    Check(Read(checkpoint/"checkpoint.sav")=="native survives archive failure"&&Read(quick/"checkpoint.sav")=="current manual world"&&
          Read(settings/"checkpoint.sav")=="brightness and progression","archive deletion preserves native latest checkpoint, quick-save source and profile settings");
    const auto remaining=GetSaveHistory().entries.size();InitializeSaveHistory(root,content);
    Check(GetSaveHistory().entries.size()==remaining,"deleted archives stay absent after relaunch");
    std::printf("PASS: %u checkpoint-history checks; fixtures %s\n",checks,root.string().c_str());
}
