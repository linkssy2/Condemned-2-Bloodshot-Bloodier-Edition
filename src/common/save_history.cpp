#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifdef _WIN32
#include <windows.h>
#else
#include <chrono>
#include <ctime>
#include <dirent.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include "core/posix_file.h"
#endif
#include <toml++/toml.hpp>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <sstream>
#include <string_view>
#include "kernel/crypto.h"
#include "core/log.h"
#include "save_history.h"

namespace condemned2 {
namespace {
namespace fs=std::filesystem;
std::mutex history_mutex;
fs::path data_root,content_root;
SaveHistoryState history;
struct Stored { SaveHistoryEntry entry;fs::path folder;std::string digest; };
std::map<std::string,Stored> stored;
constexpr uint64_t max_save_bytes=128ull*1024*1024;
std::string Text(const fs::path& path) { auto value=path.u8string();return {reinterpret_cast<const char*>(value.data()),value.size()}; }
bool ChildOf(const fs::path& path,const fs::path& root) {
    const auto relative=path.lexically_relative(root);
    return !relative.empty()&&!relative.is_absolute()&&*relative.begin()!=L".."&&relative!=L".";
}
bool SafePath(const fs::path& path,const fs::path& root) {
    // Reject junctions/symlinks, including ones pointing elsewhere inside the tree.
    if(!ChildOf(path,root))return false;
    fs::path at=root;
    for(const auto& part:path.lexically_relative(root)) {
        at/=part;
#ifdef _WIN32
        const DWORD attributes=GetFileAttributesW(at.c_str());
        if(attributes!=INVALID_FILE_ATTRIBUTES&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT))return false;
#else
        if(fs::is_symlink(fs::symlink_status(at)))return false;
#endif
    }
    return fs::weakly_canonical(path)==path;
}
std::string Hash(const std::vector<uint8_t>& bytes) {
    alignas(uint64_t) std::array<uint8_t,116> state{};std::array<uint8_t,20> hash{};
    crypto::ShaInit(state.data());crypto::ShaUpdate(state.data(),bytes.data(),bytes.size());crypto::ShaFinal(state.data(),hash.data());
    std::string result;constexpr char hex[]="0123456789abcdef";
    for(auto b:hash){result+=hex[b>>4];result+=hex[b&15];}return result;
}
std::vector<uint8_t> ReadSave(const fs::path& path) {
#ifdef _WIN32
    HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("The save is missing, busy, or unreadable.");
    LARGE_INTEGER length{};bool ok=GetFileSizeEx(file,&length)&&length.QuadPart>0&&uint64_t(length.QuadPart)<=max_save_bytes;
    std::vector<uint8_t> bytes(ok?size_t(length.QuadPart):0);DWORD read=0;
    if(ok)ok=ReadFile(file,bytes.data(),DWORD(bytes.size()),&read,nullptr)&&read==bytes.size();
    CloseHandle(file);
    if(!ok)throw std::runtime_error("The save is empty, too large, or could not be read completely.");
    return bytes;
#else
    return posix_file::Read(path,max_save_bytes);
#endif
}
void WriteNew(const fs::path& path,const void* data,size_t size) {
#ifdef _WIN32
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("Could not create a checkpoint-history file.");
    DWORD written=0;const bool ok=WriteFile(file,data,DWORD(size),&written,nullptr)&&written==size&&FlushFileBuffers(file);
    CloseHandle(file);
    if(!ok)throw std::runtime_error("Could not finish writing checkpoint history. Check free space and folder access.");
#else
    posix_file::WriteNew(path,data,size);
#endif
}
void WriteNew(const fs::path& path,const std::string& text){WriteNew(path,text.data(),text.size());}
bool ArchiveKey(const std::string& key) {
    return key.size()==19&&(key.starts_with("C2C")||key.starts_with("C2M"))&&
        key.find_first_not_of("0123456789ABCDEF",3)==std::string::npos;
}
std::string PackageKey(const fs::path& folder) {
    std::ifstream input(folder/L".content");std::string display,file;
    std::getline(input,display);std::getline(input,file);
    if(!file.empty()&&file.back()=='\r')file.pop_back();
    if(file.size()>4&&file.ends_with(".sav"))return file.substr(0,file.size()-4);
    return {};
}
void Publish() {
    history.entries.clear();for(const auto& [key,record]:stored)history.entries.push_back(record.entry);
    std::sort(history.entries.begin(),history.entries.end(),[](const auto& a,const auto& b){
        return a.key.substr(3)>b.key.substr(3);});
    ++history.revision;
}
void Failure(std::string message) {
    history.error=std::move(message);++history.revision;LOGR("save history: %s",history.error.c_str());
}
Stored ReadRecord(const fs::path& folder) {
    if(!SafePath(folder,content_root)||!SafePath(folder/L"checkpoint.sav",content_root)||
       !SafePath(folder/L".content",content_root)||!SafePath(folder/L"history.toml",content_root))
        throw std::runtime_error("A redirected checkpoint-history path was rejected.");
    const auto meta=toml::parse_file(Text(folder/L"history.toml"));
    Stored value;value.folder=folder;value.entry.key=meta["key"].value_or(std::string{});
    value.entry.saved_at=meta["saved_at"].value_or(std::string{});
    value.entry.manual=value.entry.key.starts_with("C2M");
    const auto size=meta["size"].value_or(int64_t(0));value.entry.size=size>0?uint64_t(size):0;
    value.digest=meta["sha1"].value_or(std::string{});
    if(meta["version"].value_or(0)!=1||!ArchiveKey(value.entry.key)||PackageKey(folder)!=value.entry.key||
       value.entry.saved_at.empty()||value.entry.saved_at.size()>64||value.digest.size()!=40||
       !value.entry.size||value.entry.size>max_save_bytes)
        throw std::runtime_error("A checkpoint-history record is invalid.");
    const auto bytes=ReadSave(folder/L"checkpoint.sav");
    if(bytes.size()!=value.entry.size||Hash(bytes)!=value.digest)throw std::runtime_error("A checkpoint-history file is incomplete or changed.");
    return value;
}
}
void InitializeSaveHistory(const fs::path& data_folder,const fs::path& content_folder) {
    {
        std::lock_guard lock(history_mutex);data_root=fs::weakly_canonical(data_folder);content_root=fs::weakly_canonical(content_folder);
        history={};stored.clear();
        try {
            if(!ChildOf(content_root,data_root))throw std::runtime_error("Checkpoint history requires portable storage.");
            // Only this title's save-game packages; never profile/settings packages.
            for(const auto& user:fs::directory_iterator(content_root))if(user.is_directory()) {
                const auto type=user.path()/L"534507EF"/L"00000001";
                if(!fs::exists(type))continue;
                if(!SafePath(type,content_root))throw std::runtime_error("A redirected save folder was rejected.");
                for(const auto& entry:fs::directory_iterator(type))if(entry.is_directory()) {
                    if(!SafePath(entry.path(),content_root))continue;
#ifndef _WIN32
                    // A committed deletion may leave a hidden quarantine after
                    // a process interruption. Never republish it as a loadable save.
                    if(!ArchiveKey(entry.path().filename().string()))continue;
#endif
                    const auto key=PackageKey(entry.path());
                    if(ArchiveKey(key)) {
                        try {auto record=ReadRecord(entry.path());stored.emplace(record.entry.key,std::move(record));}
                        catch(const std::exception& failure){Failure(failure.what());}
                    }
                }
            }
            Publish();
        }catch(const std::exception& failure){Failure(failure.what());}
    }
}
SaveHistoryState GetSaveHistory(){std::lock_guard lock(history_mutex);return history;}
void ReportSaveHistoryError(std::string error){std::lock_guard lock(history_mutex);Failure(std::move(error));}
bool CaptureSavePackage(const fs::path& package) {
    std::lock_guard lock(history_mutex);fs::path temporary;
    try {
        if(content_root.empty()||!SafePath(package,content_root)||!SafePath(package/L".content",content_root)||
           !SafePath(package/L"checkpoint.sav",content_root))throw std::runtime_error("A checkpoint-history source path was rejected.");
        const auto original=PackageKey(package);
        if(original!="Checkpoint"&&original!="Quick")return true;
        const auto bytes=ReadSave(package/L"checkpoint.sav");const auto digest=Hash(bytes);const bool manual=original=="Quick";
        const fs::path staging=data_root/L"save-history-pending";
        if(!SafePath(staging,data_root))throw std::runtime_error("The checkpoint-history staging path was redirected.");
        fs::create_directories(staging);
#ifdef _WIN32
        FILETIME clock{};GetSystemTimeAsFileTime(&clock);uint64_t ticks=(uint64_t(clock.dwHighDateTime)<<32)|clock.dwLowDateTime;
        SYSTEMTIME now{};GetSystemTime(&now);char stamp[32];
        std::snprintf(stamp,sizeof(stamp),"%04u-%02u-%02u %02u:%02u:%02u UTC",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
#else
        const auto clock=std::chrono::system_clock::now();
        uint64_t ticks=std::chrono::duration_cast<std::chrono::nanoseconds>(clock.time_since_epoch()).count()/100+116444736000000000ull;
        const auto time=std::chrono::system_clock::to_time_t(clock);std::tm now{};gmtime_r(&time,&now);char stamp[32];
        std::strftime(stamp,sizeof(stamp),"%Y-%m-%d %H:%M:%S UTC",&now);
#endif
        std::string key;fs::path target;bool allocated=false;
        for(unsigned attempt=0;attempt<10000;++attempt,++ticks) {
            char suffix[17];std::snprintf(suffix,sizeof(suffix),"%016llX",static_cast<unsigned long long>(ticks));
            key=std::string(manual?"C2M":"C2C")+suffix;temporary=staging/key;target=package.parent_path()/key;
            if(fs::exists(target)||stored.contains(key))continue;
            if(fs::create_directory(temporary)){allocated=true;break;}
            temporary.clear();
        }
        if(!allocated){temporary.clear();throw std::runtime_error("Could not allocate a new checkpoint-history entry.");}
        if(!SafePath(target,content_root))throw std::runtime_error("Could not allocate a new checkpoint-history entry.");
        WriteNew(temporary/L"checkpoint.sav",bytes.data(),bytes.size());
        WriteNew(temporary/L".content",std::string(manual?"Manual save ":"Checkpoint ")+stamp+'\n'+key+".sav\n");
        const std::string metadata="version = 1\nkey = \""+key+"\"\nsaved_at = \""+stamp+"\"\nsize = "+std::to_string(bytes.size())+"\nsha1 = \""+digest+"\"\n";
        WriteNew(temporary/L"history.toml",metadata);
#ifdef _WIN32
        if(!MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Could not publish checkpoint history. Your current save is unchanged.");
#else
        posix_file::SyncDirectory(temporary);
        posix_file::Check(::syscall(SYS_renameat2,AT_FDCWD,temporary.c_str(),AT_FDCWD,target.c_str(),RENAME_NOREPLACE)==0);
        posix_file::SyncDirectory(target.parent_path());
        posix_file::SyncDirectory(staging);
#endif
        temporary.clear();Stored record{{key,manual,stamp,bytes.size()},target,digest};stored.emplace(key,std::move(record));
        history.error.clear();Publish();LOGR("save history: preserved %s bytes=%llu",key.c_str(),static_cast<unsigned long long>(bytes.size()));return true;
    }catch(const std::exception& failure) {
        if(!temporary.empty()&&ChildOf(temporary,data_root/L"save-history-pending")&&SafePath(temporary,data_root)){
            std::error_code ignored;fs::remove_all(temporary,ignored);
        }
        Failure(std::string("Could not preserve checkpoint history: ")+failure.what());return false;
    }
}
bool ValidateHistorySave(const std::string& key,std::string& error) {
    std::lock_guard lock(history_mutex);error.clear();
    const auto found=stored.find(key);if(found==stored.end()){error="This saved checkpoint is no longer available.";return false;}
    try {const auto checked=ReadRecord(found->second.folder);if(checked.entry.key!=key||checked.digest!=found->second.digest)throw std::runtime_error("The selected save changed. Reopen Saves and try again.");return true;}
    catch(const std::exception& failure){error=failure.what();return false;}
}
bool DeleteHistorySave(const std::string& key,uint64_t expected_revision,std::string& error) {
    std::lock_guard lock(history_mutex);error.clear();
    const auto found=stored.find(key);
    if(!ArchiveKey(key)||expected_revision!=history.revision||found==stored.end()){
        error="The selected save changed. Reopen Saves and try again.";return false;
    }
#ifdef _WIN32
    struct Handles {
        std::vector<HANDLE> values;
        ~Handles(){for(HANDLE handle:values)if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);}
        HANDLE Open(const fs::path& path,DWORD access,bool directory) {
            const HANDLE handle=CreateFileW(path.c_str(),access,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                FILE_FLAG_OPEN_REPARSE_POINT|(directory?FILE_FLAG_BACKUP_SEMANTICS:0),nullptr);
            if(handle==INVALID_HANDLE_VALUE)throw std::runtime_error("The save is busy or cannot be deleted. Try again after other file operations finish.");
            values.push_back(handle);BY_HANDLE_FILE_INFORMATION info{};
            if(!GetFileInformationByHandle(handle,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||
               bool(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=directory)
                throw std::runtime_error("A redirected or replaced save path was rejected.");
            return handle;
        }
    } locked;
    try {
        const auto folder=found->second.folder;
        if(data_root.empty()||!ChildOf(folder,content_root)||folder.filename()!=key||!SafePath(folder,data_root))
            throw std::runtime_error("The selected save is not an owned archive.");
        // Keep every ancestor and the archive itself immovable while validating
        // and deleting the exact opened files. No recursive path deletion.
        fs::path at=data_root;
        locked.Open(at,FILE_READ_ATTRIBUTES,true);
        for(const auto& part:folder.parent_path().lexically_relative(data_root)){
            at/=part;locked.Open(at,FILE_READ_ATTRIBUTES,true);
        }
        const HANDLE directory=locked.Open(folder,DELETE|FILE_LIST_DIRECTORY|FILE_READ_ATTRIBUTES,true);
        constexpr const wchar_t* names[]={L"checkpoint.sav",L".content",L"history.toml"};
        unsigned count=0;
        for(const auto& entry:fs::directory_iterator(folder)){
            const auto name=entry.path().filename();
            if(std::none_of(std::begin(names),std::end(names),[&](const auto* expected){return name==expected;}))
                throw std::runtime_error("The archive contains unexpected files. Nothing was deleted.");
            ++count;
        }
        if(count!=3)throw std::runtime_error("The archive is incomplete. Nothing was deleted.");
        std::array<HANDLE,3> files;
        const size_t file_start=locked.values.size();
        for(size_t i=0;i<files.size();++i)files[i]=locked.Open(folder/names[i],GENERIC_READ|DELETE,false);
        const auto read=[](HANDLE handle,uint64_t maximum){
            LARGE_INTEGER size{};
            if(!GetFileSizeEx(handle,&size)||size.QuadPart<=0||uint64_t(size.QuadPart)>maximum)
                throw std::runtime_error("The selected save changed. Nothing was deleted.");
            std::vector<uint8_t> bytes(size_t(size.QuadPart));DWORD got=0;
            if(!ReadFile(handle,bytes.data(),DWORD(bytes.size()),&got,nullptr)||got!=bytes.size())
                throw std::runtime_error("The selected save could not be verified. Nothing was deleted.");
            return bytes;
        };
        const auto bytes=read(files[0],max_save_bytes),content=read(files[1],8192),metadata=read(files[2],8192);
        const auto meta=toml::parse(std::string(reinterpret_cast<const char*>(metadata.data()),metadata.size()));
        std::istringstream package(std::string(reinterpret_cast<const char*>(content.data()),content.size()));
        std::string display,filename;std::getline(package,display);std::getline(package,filename);
        if(!filename.empty()&&filename.back()=='\r')filename.pop_back();
        const auto& record=found->second;
        if(filename!=key+".sav"||meta["version"].value_or(0)!=1||meta["key"].value_or(std::string{})!=key||
           meta["saved_at"].value_or(std::string{})!=record.entry.saved_at||
           meta["size"].value_or(int64_t(0))!=int64_t(record.entry.size)||meta["sha1"].value_or(std::string{})!=record.digest||
           bytes.size()!=record.entry.size||Hash(bytes)!=record.digest)
            throw std::runtime_error("The selected save changed. Nothing was deleted.");
        FILE_DISPOSITION_INFO disposition{TRUE};
        size_t marked=0;
        for(;marked<files.size();++marked)if(!SetFileInformationByHandle(files[marked],FileDispositionInfo,&disposition,sizeof(disposition)))break;
        if(marked!=files.size()){
            disposition.DeleteFile=FALSE;bool restored=true;
            for(size_t i=0;i<marked;++i)if(!SetFileInformationByHandle(files[i],FileDispositionInfo,&disposition,sizeof(disposition)))restored=false;
            if(!restored){stored.erase(found);Publish();throw std::runtime_error("The save could not be fully deleted or restored. Reopen Saves to refresh the list.");}
            throw std::runtime_error("The save could not be deleted. Nothing was deleted; check file permissions and try again.");
        }
        for(size_t i=0;i<files.size();++i){CloseHandle(files[i]);locked.values[file_start+i]=INVALID_HANDLE_VALUE;}
        stored.erase(found);history.error.clear();Publish();
        if(!SetFileInformationByHandle(directory,FileDispositionInfo,&disposition,sizeof(disposition)))
            throw std::runtime_error("The save data was deleted, but its empty archive folder could not be removed.");
        LOGR("save history: deleted %s",key.c_str());return true;
    }catch(const std::exception& failure){error=failure.what();Failure(error);return false;}
#else
    try {
        const auto folder=found->second.folder;
        if(data_root.empty()||!ChildOf(folder,content_root)||folder.filename()!=key||!SafePath(folder,data_root))
            throw std::runtime_error("The selected save is not an owned archive.");
        // Open each component without following symlinks; subsequent operations
        // stay relative to these descriptors even if an ancestor is renamed.
        std::vector<std::unique_ptr<posix_file::File>> directories;
        directories.emplace_back(std::make_unique<posix_file::File>(::open(data_root.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)));
        for(const auto& part:folder.parent_path().lexically_relative(data_root))
            directories.emplace_back(std::make_unique<posix_file::File>(::openat(directories.back()->fd,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)));
        const int parent=directories.back()->fd;
        posix_file::File directory(::openat(parent,key.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
        posix_file::Check(::flock(directory.fd,LOCK_EX|LOCK_NB)==0);
        constexpr const char* names[]={"checkpoint.sav",".content","history.toml"};
        std::unique_ptr<DIR,decltype(&closedir)> entries(::fdopendir(::dup(directory.fd)),closedir);
        if(!entries)throw std::runtime_error("The save folder cannot be read.");
        unsigned count=0;
        while(auto entry=::readdir(entries.get())) {
            const std::string_view name(entry->d_name);if(name=="."||name=="..")continue;
            if(std::none_of(std::begin(names),std::end(names),[&](const char* expected){return name==expected;}))
                throw std::runtime_error("The archive contains unexpected files. Nothing was deleted.");
            ++count;
        }
        if(count!=3)throw std::runtime_error("The archive is incomplete. Nothing was deleted.");
        std::array<std::unique_ptr<posix_file::File>,3> files;
        std::array<std::vector<uint8_t>,3> bytes;
        std::array<struct stat,3> identities{};
        for(size_t i=0;i<files.size();++i) {
            files[i]=std::make_unique<posix_file::File>(::openat(directory.fd,names[i],O_RDONLY|O_NOFOLLOW|O_CLOEXEC));
            posix_file::Check(::flock(files[i]->fd,LOCK_EX|LOCK_NB)==0);
            bytes[i]=posix_file::Read(files[i]->fd,i?8192:max_save_bytes);
            posix_file::Check(::fstat(files[i]->fd,&identities[i])==0);
        }
        const auto meta=toml::parse(std::string(reinterpret_cast<const char*>(bytes[2].data()),bytes[2].size()));
        std::istringstream package(std::string(reinterpret_cast<const char*>(bytes[1].data()),bytes[1].size()));
        std::string display,filename;std::getline(package,display);std::getline(package,filename);
        if(!filename.empty()&&filename.back()=='\r')filename.pop_back();
        const auto& record=found->second;
        if(filename!=key+".sav"||meta["version"].value_or(0)!=1||meta["key"].value_or(std::string{})!=key||
           meta["saved_at"].value_or(std::string{})!=record.entry.saved_at||
           meta["size"].value_or(int64_t(0))!=int64_t(record.entry.size)||meta["sha1"].value_or(std::string{})!=record.digest||
           bytes[0].size()!=record.entry.size||Hash(bytes[0])!=record.digest)
            throw std::runtime_error("The selected save changed. Nothing was deleted.");
        struct stat opened{},current{};posix_file::Check(::fstat(directory.fd,&opened)==0);
        posix_file::Check(::fstatat(parent,key.c_str(),&current,AT_SYMLINK_NOFOLLOW)==0);
        if(opened.st_dev!=current.st_dev||opened.st_ino!=current.st_ino)
            throw std::runtime_error("The save folder changed. Nothing was deleted.");
        const auto quarantine=".deleting-"+key;
        posix_file::Check(::syscall(SYS_renameat2,parent,key.c_str(),parent,quarantine.c_str(),RENAME_NOREPLACE)==0);
        size_t removed=0;
        try {
            posix_file::Check(::fstatat(parent,quarantine.c_str(),&current,AT_SYMLINK_NOFOLLOW)==0);
            if(opened.st_dev!=current.st_dev||opened.st_ino!=current.st_ino)
                throw std::runtime_error("The save folder changed during deletion.");
            for(size_t i=0;i<files.size();++i) {
                struct stat item{};posix_file::Check(::fstatat(directory.fd,names[i],&item,AT_SYMLINK_NOFOLLOW)==0);
                if(item.st_dev!=identities[i].st_dev||item.st_ino!=identities[i].st_ino)
                    throw std::runtime_error("An archive file changed during deletion.");
            }
            for(;removed<files.size();++removed)posix_file::Check(::unlinkat(directory.fd,names[removed],0)==0);
            posix_file::Check(::fsync(directory.fd)==0);
            posix_file::Check(::unlinkat(parent,quarantine.c_str(),AT_REMOVEDIR)==0);
        }catch(...) {
            // Recover already removed files from the verified bytes before
            // making the archive visible again. Never overwrite a replacement.
            for(size_t i=0;i<removed;++i) {
                posix_file::File restore(::openat(directory.fd,names[i],O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
                size_t done=0;while(done<bytes[i].size()) {
                    const auto n=::write(restore.fd,bytes[i].data()+done,bytes[i].size()-done);
                    if(n<0&&errno==EINTR)continue;
                    posix_file::Check(n>0);done+=size_t(n);
                }
                posix_file::Check(::fsync(restore.fd)==0);
            }
            posix_file::Check(::syscall(SYS_renameat2,parent,quarantine.c_str(),parent,key.c_str(),RENAME_NOREPLACE)==0);
            throw;
        }
        stored.erase(found);history.error.clear();Publish();
        posix_file::Check(::fsync(parent)==0);
        LOGR("save history: deleted %s",key.c_str());return true;
    }catch(const std::exception& failure){error=failure.what();Failure(error);return false;}
#endif
}
}
