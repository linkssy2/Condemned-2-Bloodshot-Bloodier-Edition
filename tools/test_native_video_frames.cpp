// A queued renderer must consume the old movie planes before native teardown
// can free/reuse them. The fake backend deliberately stalls that read.
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <mutex>
#include "gpu/backend.h"
#include "xdk/hle.h"
namespace {
std::array<uint8_t,4096> memory{};
unsigned drains=0,checks=0;
void Check(bool okay,const char* why){++checks;if(!okay){std::fprintf(stderr,"FAIL: %s\n",why);std::_Exit(1);}}
}
namespace kernel { uint8_t* g_base=memory.data();void UseHostCores(){} }
namespace mem { bool IsCommitted(uint32_t at){return at>0&&at<memory.size();} }
namespace logx { void Write(Level,const char*,...){} }
namespace d3d { void DrainGuestReads(){++drains;} }
#include "../src/game/native_video_frames.cpp"
#include "../sdk/runtime/gpu/threaded.cpp"
namespace {
class Reader final:public gpu::Backend {
public:
    gpu::ShaderInfo info{};
    std::array<uint8_t,3> planes{16,128,128},seen{};
    unsigned reads=0;
    unsigned completed_drains=0;
    std::thread::id reader_thread{},drain_thread{};
    std::future<void> background;
    bool async_present=false;
    std::mutex lock;
    std::condition_variable changed;
    bool entered=false,release=false;
    bool Init(uint32_t,uint32_t)override{return true;}
    gpu::Shader* CreateShader(gpu::ShaderStage,const uint32_t*,size_t)override{return nullptr;}
    const gpu::ShaderInfo& Info(const gpu::Shader*)const override{return info;}
    void Draw(const gpu::State&,const gpu::DrawArgs&)override{
        std::unique_lock guard(lock);entered=true;changed.notify_all();
        changed.wait(guard,[&]{return release;});seen=planes;++reads;reader_thread=std::this_thread::get_id();
    }
    void Clear(const gpu::State&,uint32_t,const float[4],float,uint32_t,const gpu::Rect*)override{}
    void Resolve(const gpu::State&,const gpu::ResolveArgs&)override{}
    void Present(const uint32_t[6],uint64_t)override{
        reader_thread=std::this_thread::get_id();
        if(async_present)background=std::async(std::launch::async,[this]{
            std::unique_lock guard(lock);entered=true;changed.notify_all();
            changed.wait(guard,[&]{return release;});seen=planes;++reads;
        });
    }
    void BeginQuery(uint32_t)override{}
    void EndQuery(uint32_t)override{}
    bool QueryResult(uint32_t,uint32_t&)override{return true;}
    void DrainGuestReads()override{if(background.valid())background.get();drain_thread=std::this_thread::get_id();++completed_drains;}
    void WaitForRead(){std::unique_lock guard(lock);Check(changed.wait_for(guard,std::chrono::seconds(2),[&]{return entered;}),"pending draw dispatched by drain");}
    void Release(){std::lock_guard guard(lock);release=true;changed.notify_all();}
};
void CheckQueue(unsigned draws){
    auto inner=std::make_unique<Reader>();auto* reader=inner.get();
    auto queue=gpu::Threaded(std::move(inner));Check(queue->Init(1280,720),"queue initializes");queue->DrainGuestReads();
    gpu::State state{};state.vs=reinterpret_cast<gpu::Shader*>(uintptr_t(1));gpu::DrawArgs draw{};
    for(unsigned i=0;i<draws;++i)queue->Draw(state,draw);
    uint32_t fence=0;queue->Signal(&fence,__builtin_bswap32(1u));
    auto done=std::async(std::launch::async,[&]{queue->DrainGuestReads();});
    reader->WaitForRead();
    Check(done.wait_for(std::chrono::milliseconds(10))==std::future_status::timeout,"teardown waits for actual texture read");
    Check(std::atomic_ref<uint32_t>(fence).load()==0,"drain does not prematurely pass queued fence");
    reader->Release();Check(done.wait_for(std::chrono::seconds(2))==std::future_status::ready,"drain completes without another present or title callback");done.get();
    Check(reader->reads==draws&&reader->seen==reader->planes,"pending and queued reads preserve old YUV planes");
    Check(reader->completed_drains==2&&reader->drain_thread==reader->reader_thread,"inner background-read drain runs after draws on the render thread");
    Check(fence==__builtin_bswap32(1u),"fence executes after preceding draw");
    reader->planes.fill(0);queue->Draw(state,draw);queue->DrainGuestReads();
    Check(reader->reads==draws+1&&reader->seen==reader->planes,"later resource reuse sees new memory");
}
void CheckBackground(){
    auto inner=std::make_unique<Reader>();auto* reader=inner.get();reader->async_present=true;
    auto queue=gpu::Threaded(std::move(inner));Check(queue->Init(1280,720),"background reader initializes");
    const uint32_t front[6]={};queue->Present(front);reader->WaitForRead();
    auto done=std::async(std::launch::async,[&]{queue->DrainGuestReads();});
    Check(done.wait_for(std::chrono::milliseconds(10))==std::future_status::timeout,"drain includes asynchronous post-present guest reads");
    reader->Release();Check(done.wait_for(std::chrono::seconds(2))==std::future_status::ready,"background read drain completes");done.get();
    Check(reader->seen==reader->planes&&reader->reads==1,"background reader consumes original planes before teardown");
    Check(reader->drain_thread==reader->reader_thread,"background completion is joined by render thread");
}
}
int main(){
    PPCContext ctx{};ctx.r[27]=128;ctx.r[3]=0x12345678;
    auto original=ctx;auto before=memory;
    FinishMovieFrameReads(ctx,memory.data());Check(drains==0,"empty video needs no drain");
    kernel::W32(128+0x1C,512);kernel::W32(128+0x80,2);before=memory;
    FinishMovieFrameReads(ctx,memory.data());
    Check(drains==1,"active native video drains before freeing planes");
    Check(memory==before&&std::memcmp(&ctx,&original,sizeof(ctx))==0,"teardown hook preserves guest registers and memory");
    kernel::W32(128+0x80,3);FinishMovieFrameReads(ctx,memory.data());Check(drains==1,"invalid layout does not drain");
    ctx.r[27]=0xFFFFFF80;FinishMovieFrameReads(ctx,memory.data());Check(drains==1,"invalid object is rejected");
    CheckQueue(1);CheckQueue(35);CheckBackground();
    std::printf("PASS: %u native video lifetime checks\n",checks);
}
