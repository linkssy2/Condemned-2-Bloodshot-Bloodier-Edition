#include "core/log.h"
#include "gpu/present_trace.h"
#include "xdk/frame_pacing_trace.h"
#include "xdk/audio_graph_trace.h"
#include "xdk/audio_glitch_trace.h"
#include "audio/xma_decode_trace.h"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    if(argc!=3)return 2;
    const auto mode=std::filesystem::path(argv[1]).string();
    const bool enabled=mode=="on"||mode=="on-quiet", tracing=mode=="on";
    const auto root=std::filesystem::absolute(argv[2]);
    const auto fallback=root/"default-logs";
    auto require=[](bool value,const char* message){if(!value){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}};
    logx::Init(fallback,"game");
    require(enabled||!std::filesystem::exists(fallback),"default runtime must not create a log folder");
    int report=0,debug=0,info=0,warning=0,error=0,first=0;
    LOGR("report %d",++report);
    LOGD("debug %d",++debug);
    LOGI("info %d",++info);
    LOGW("warning %d",++warning);
    LOGE("meaningful error %d",++error);
    LOG_FIRST(2,"bounded info %d",++first);
    logx::Flush();
    require(report==int(enabled),"disabled report must skip argument evaluation");
    require(debug==int(enabled&&logx::kVerbose)&&info==debug&&warning==debug&&first==debug,
            "verbose arguments and counters require diagnostics and debug build");
    require(error==1,"errors must remain available without diagnostics");
    require(gpu::PresentTrace::Enabled()==enabled,"present timing follows master opt-in without debug switches");
    require(d3d::FramePacingTrace::Enabled()==enabled,"guest pacing timing follows master opt-in without debug switches");
    require(xaudio::AudioGraphTrace::Enabled()==tracing,"audio graph observations need master opt-in");
    require(xaudio::AudioGlitchTrace::Enabled()==tracing,"audio glitch observations need master opt-in");
    require(audio::XmaDecodeTrace::Enabled()==tracing,"decoder observations need master opt-in");
    if(enabled) {
        const std::filesystem::path log_path(std::u8string(logx::Path().begin(),logx::Path().end()));
        require(log_path==root/"diagnostics"/"engine.log","opt-in log belongs to run folder with distinct name");
        require(!std::filesystem::exists(fallback),"opt-in run folder replaces default log folder");
        std::ifstream stream(log_path);
        const std::string data((std::istreambuf_iterator<char>(stream)),{});
        require(data.find("report 1")!=std::string::npos&&data.find("meaningful error 1")!=std::string::npos,
                "opt-in log retains reports and meaningful errors");
    } else require(logx::Path().empty(),"disabled logger must expose no file path");
    std::puts("PASS: diagnostic defaults, lazy arguments, trace gates, error retention, run folder");
}
