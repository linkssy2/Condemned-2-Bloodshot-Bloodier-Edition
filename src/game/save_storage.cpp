#include "xdk/hle.h"
#include "common/save_history.h"
#include "save_storage.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>

namespace condemned2 {
namespace {
namespace fs=std::filesystem;
std::mutex storage_mutex;
struct Transaction {
    fs::path folder;
    unsigned handles=0;
    bool dirty=false,failed=false;
    std::vector<uint8_t> expected,touched;
};
struct OpenFile {std::shared_ptr<Transaction> transaction;uint64_t position=0;};
std::map<std::string,std::shared_ptr<Transaction>> packages;
std::map<uint32_t,OpenFile> files;
kernel::ExportFn create_content=nullptr,create_content_ex=nullptr,close_content=nullptr;
kernel::ExportFn create_file=nullptr,open_file=nullptr,write_file=nullptr,write_gather=nullptr,close_file=nullptr,query_file=nullptr;
bool Readable(uint32_t address,uint32_t size) {
    if(!address||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)if(!mem::IsCommitted(uint32_t(at)))return false;
    return true;
}
std::string Upper(std::string value){for(char& ch:value)if(ch>='a'&&ch<='z')ch-=32;return value;}
void TrackContent(PPCContext& ctx,uint8_t* base,kernel::ExportFn original) {
    kernel::Args args{ctx};const std::string root=kernel::ReadCString(args[1]);
    const std::string key=Upper(kernel::ReadCString(args[2]+0x108,42));
    const uint32_t overlapped=original==create_content?args[6]:args[8];
    original(ctx,base);
    const bool success=ctx.r[3]==0||(ctx.r[3]==997&&Readable(overlapped,4)&&kernel::R32(overlapped)==0);
    if(!success||(key!="CHECKPOINT.SAV"&&key!="QUICK.SAV"))return;
    try {
        const auto folder=fs::path(kernel::ResolvePath(root+":",0));if(folder.empty())return;
        std::lock_guard lock(storage_mutex);
        if(packages.contains(Upper(root)))packages[Upper(root)]->failed=true;
        packages[Upper(root)]=std::make_shared<Transaction>();packages[Upper(root)]->folder=folder;
    }catch(const std::exception& failure){ReportSaveHistoryError(failure.what());}
}
void CreateContent(PPCContext& ctx,uint8_t* base){TrackContent(ctx,base,create_content);}
void CreateContentEx(PPCContext& ctx,uint8_t* base){TrackContent(ctx,base,create_content_ex);}
void TrackOpen(PPCContext& ctx,uint8_t* base,kernel::ExportFn original) {
    kernel::Args args{ctx};const uint32_t output=args[0],attrs=args[2];fs::path path;
    if(Readable(attrs,8))path=kernel::ResolvePath(kernel::ReadAnsiString(kernel::R32(attrs+4)),kernel::R32(attrs));
    original(ctx,base);
    if(int32_t(ctx.r[3])<0||!Readable(output,4)||Upper(path.filename().string())!="CHECKPOINT.SAV")return;
    std::lock_guard lock(storage_mutex);
    for(const auto& [root,transaction]:packages)if(transaction->folder==path.parent_path()){
        const uint32_t handle=kernel::R32(output);
        files[handle]={transaction};++transaction->handles;return;
    }
}
void CreateFile(PPCContext& ctx,uint8_t* base){TrackOpen(ctx,base,create_file);}
void OpenExisting(PPCContext& ctx,uint8_t* base){TrackOpen(ctx,base,open_file);}
bool Position(PPCContext& ctx,uint8_t* base,uint32_t handle,uint64_t& position) {
    // Query the real file cursor: native reads and seeks can precede a write.
    const uint32_t sp=uint32_t(ctx.r[1]);if(sp<0x80||!Readable(sp-0x80,32)||!query_file)return false;
    const uint32_t scratch=sp-0x80;std::array<uint8_t,32> saved{};std::memcpy(saved.data(),kernel::HostPtr(scratch),saved.size());
    PPCContext query=ctx;query.r[3]=handle;query.r[4]=scratch;query.r[5]=scratch+16;query.r[6]=8;query.r[7]=14;
    query_file(query,base);const bool ok=int32_t(query.r[3])>=0&&kernel::R32(scratch)==0;
    if(ok)position=kernel::R64(scratch+16);
    std::memcpy(kernel::HostPtr(scratch),saved.data(),saved.size());return ok;
}
void TrackWrite(PPCContext& ctx,uint8_t* base,kernel::ExportFn original,bool gather) {
    kernel::Args args{ctx};const uint32_t handle=args[0],buffer=args[5],size=args[6],offset=args[7],iosb=args[4];
    std::shared_ptr<Transaction> transaction;uint64_t position=0;std::vector<uint8_t> bytes;
    {
        std::lock_guard lock(storage_mutex);const auto found=files.find(handle);
        if(found!=files.end()) {
            transaction=found->second.transaction;position=found->second.position;
            if(Readable(offset,8)&&int64_t(kernel::R64(offset))>=0)position=kernel::R64(offset);
            else if(!Position(ctx,base,handle,position))transaction->failed=true;
            if(position>128ull*1024*1024||size>128ull*1024*1024-position)transaction->failed=true;
            else {
                bytes.resize(size);
                for(uint32_t at=0;at<size;) {
                    const uint32_t count=gather?std::min(4096u,size-at):size;
                    const uint32_t source=gather?(Readable(buffer+(at/4096)*8,8)?kernel::R32(buffer+(at/4096)*8+4):0):buffer;
                    if(!Readable(source,count)){transaction->failed=true;bytes.clear();break;}
                    std::memcpy(bytes.data()+at,kernel::HostPtr(source),count);at+=count;
                }
            }
        }
    }
    original(ctx,base);if(!transaction)return;
    std::lock_guard lock(storage_mutex);
    transaction->dirty=transaction->dirty||size!=0;
    if(int32_t(ctx.r[3])<0||!Readable(iosb,8)||kernel::R32(iosb)!=0||kernel::R32(iosb+4)!=size||bytes.size()!=size){transaction->failed=true;return;}
    if(!transaction->failed) {
        const size_t end=size_t(position)+size;
        transaction->expected.resize(std::max(end,transaction->expected.size()));transaction->touched.resize(transaction->expected.size());
        std::copy(bytes.begin(),bytes.end(),transaction->expected.begin()+size_t(position));
        std::fill(transaction->touched.begin()+size_t(position),transaction->touched.begin()+end,1);
    }
    const auto found=files.find(handle);if(found!=files.end())found->second.position=position+size;
}
void WriteFile(PPCContext& ctx,uint8_t* base){TrackWrite(ctx,base,write_file,false);}
void WriteGather(PPCContext& ctx,uint8_t* base){TrackWrite(ctx,base,write_gather,true);}
void CloseFile(PPCContext& ctx,uint8_t* base) {
    const uint32_t handle=uint32_t(ctx.r[3]);
    close_file(ctx,base);
    std::lock_guard lock(storage_mutex);const auto found=files.find(handle);if(found==files.end())return;
    if(int32_t(ctx.r[3])<0)found->second.transaction->failed=true;
    else {--found->second.transaction->handles;files.erase(found);}
}
void CloseContent(PPCContext& ctx,uint8_t* base) {
    kernel::Args args{ctx};const auto root=Upper(kernel::ReadCString(args[0]));const uint32_t overlapped=args[1];
    close_content(ctx,base);
    std::shared_ptr<Transaction> transaction;
    {
        std::lock_guard lock(storage_mutex);const auto found=packages.find(root);if(found==packages.end())return;
        transaction=found->second;packages.erase(found);
        if(ctx.r[3]!=0&&!(ctx.r[3]==997&&Readable(overlapped,4)&&kernel::R32(overlapped)==0))transaction->failed=true;
        if(transaction->handles)transaction->failed=true;
    }
    if(!transaction->dirty)return;
    try {
        if(transaction->failed)throw std::runtime_error("The native save did not finish cleanly; no history entry was published.");
        // The SDK's fclose/fflush do not report disk errors: compare completed bytes before archiving.
        std::ifstream input(transaction->folder/L"checkpoint.sav",std::ios::binary);
        std::vector<uint8_t> actual(transaction->expected.size());input.read(reinterpret_cast<char*>(actual.data()),actual.size());
        if(size_t(input.gcount())!=actual.size())throw std::runtime_error("The native save was incomplete; no history entry was published.");
        for(size_t i=0;i<actual.size();++i)if(transaction->touched[i]&&actual[i]!=transaction->expected[i])
            throw std::runtime_error("The native save could not be verified; no history entry was published.");
        input.close();CaptureSavePackage(transaction->folder);
    }catch(const std::exception& failure){ReportSaveHistoryError(failure.what());}
}
}
void InstallSaveStorageObservers() {
    if(create_content)return;
    struct Hook {kernel::Library library;uint32_t ordinal;kernel::ExportFn* original;kernel::ExportFn observer;};
    const Hook hooks[]={
        {kernel::Library::Xam,0x258,&create_content,CreateContent},{kernel::Library::Xam,0x259,&create_content_ex,CreateContentEx},
        {kernel::Library::Xam,0x25A,&close_content,CloseContent},
        {kernel::Library::Kernel,0xD2,&create_file,CreateFile},{kernel::Library::Kernel,0xDF,&open_file,OpenExisting},
        {kernel::Library::Kernel,0xFF,&write_file,WriteFile},{kernel::Library::Kernel,0x100,&write_gather,WriteGather},
        {kernel::Library::Kernel,0xCF,&close_file,CloseFile}};
    query_file=kernel::FindExport(kernel::Library::Kernel,0xE8);
    for(const auto& hook:hooks)if(!query_file||!kernel::FindExport(hook.library,hook.ordinal)){
        ReportSaveHistoryError("Checkpoint history could not attach to the native save system.");return;}
    for(const auto& hook:hooks){*hook.original=kernel::FindExport(hook.library,hook.ordinal);kernel::RegisterExport(hook.library,hook.ordinal,hook.observer);}
}
}
