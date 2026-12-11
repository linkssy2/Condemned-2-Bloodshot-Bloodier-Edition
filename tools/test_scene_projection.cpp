// Real render queue: projection metadata must be copied even when no register
// or shader constant bank changes, and must not follow producer thread state.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../sdk/runtime/gpu/threaded.cpp"

namespace kernel { void UseHostCores() {} uint8_t* g_base; }
namespace logx { void Write(Level,const char*,...) {} }
namespace gpu { void ForEachShader(const std::function<void(Shader&, const std::string&)>&) {} }
namespace {
unsigned checks;
void Check(bool ok,const char* message) {
    ++checks;
    if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}
}
struct Result { std::vector<gpu::SceneProjection> states; std::vector<char> ops; };
struct Backend final:gpu::Backend {
    std::shared_ptr<Result> result;
    explicit Backend(std::shared_ptr<Result> r):result(std::move(r)){}
    bool Init(uint32_t,uint32_t)override{return true;}
    gpu::Shader* CreateShader(gpu::ShaderStage,const uint32_t*,size_t)override{return nullptr;}
    const gpu::ShaderInfo& Info(const gpu::Shader*)const override{static gpu::ShaderInfo i;return i;}
    void Save(const gpu::State& s,char op){
        Check(!gpu::current_scene_projection.valid,"producer metadata does not leak into render thread TLS");
        result->states.push_back(s.scene_projection);result->ops.push_back(op);
    }
    void Draw(const gpu::State& s,const gpu::DrawArgs&)override{Save(s,'D');}
    void Clear(const gpu::State& s,uint32_t,const float[4],float,uint32_t,const gpu::Rect*)override{Save(s,'C');}
    void Resolve(const gpu::State& s,const gpu::ResolveArgs&)override{Save(s,'R');}
    void Present(const uint32_t[6],uint64_t)override{}
    void BeginQuery(uint32_t)override{}
    void EndQuery(uint32_t)override{}
    bool QueryResult(uint32_t,uint32_t&)override{return false;}
};
}
int main(){
    auto result=std::make_shared<Result>();auto queue=gpu::Threaded(std::make_unique<Backend>(result));
    Check(queue->Init(1280,720),"queue starts");
    gpu::State state;state.vs=reinterpret_cast<gpu::Shader*>(1);
    gpu::current_scene_projection={42,.9f,.5f,.02f,-.01f,2.2f,{0,0,1280,720},true,true};
    state.scene_projection=gpu::current_scene_projection;
    const auto original=state.scene_projection;
    queue->Draw(state,{});queue->Resolve(state,{});
    state.changed_regs[0]=state.changed_regs[1]=0;
    state.scene_projection.opaque_pass=false;state.scene_projection.lighting_complete=true;queue->Draw(state,{});
    state.scene_projection={};const float color[4]{};queue->Clear(state,gpu::kClearZ,color,1,0,nullptr);
    state.scene_projection={43,1.2f,.6f,0,0,3,{0,0,1920,1080},true,true};queue->Resolve(state,{});
    state.scene_projection={};gpu::current_scene_projection={};
    queue.reset();
    Check(result->ops==std::vector<char>({'D','R','D','C','R'}),"draw/resolve/clear ordering preserved");
    Check(result->states.size()==5,"all commands delivered");
    for(unsigned i=0;i<2;++i){const auto& p=result->states[i];
        Check(p.id==original.id&&p.valid&&p.opaque_pass&&!p.lighting_complete&&p.tan_x==original.tan_x&&p.tan_y==original.tan_y&&
              p.offset_x==original.offset_x&&p.offset_y==original.offset_y&&p.near_z==original.near_z&&
              p.viewport.x1==0&&p.viewport.y1==0&&p.viewport.x2==1280&&p.viewport.y2==720,
              "draw and resolve own exact projection copies after producer mutations");}
    Check(result->states[2].id==42&&result->states[2].valid&&!result->states[2].opaque_pass&&result->states[2].lighting_complete,
          "lighting completion copied despite unchanged register banks");
    Check(!result->states[3].valid&&result->states[3].id==0&&!result->states[3].lighting_complete,"clear outside scene does not retain previous camera");
    Check(result->states[4].id==43&&result->states[4].near_z==3&&result->states[4].viewport.x2==1920,
          "next camera scope owns independent fields");
    std::printf("PASS: %u queued scene projection checks\n",checks);
}
