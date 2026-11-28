// Bounded silent Windows output probe. It opens only its own shared XAudio2 session;
// it never changes endpoint configuration or controls a game process.
#include <cmath>
#include <cstdarg>
#include <cstdio>
#ifdef C2_AUDIO_WITH_SDL3
#include <SDL3/SDL.h>
#endif
#ifndef _WIN32
#include <thread>
#include <unistd.h>
static void Sleep(unsigned ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
#endif
#include "../sdk/runtime/audio/xaudio2.cpp"
namespace logx {
void Write(Level, const char* format, ...) {
    va_list args; va_start(args, format); std::vfprintf(stderr, format, args); va_end(args); std::fputc('\n', stderr);
}
}
int main() {
#ifdef C2_AUDIO_WITH_SDL3
    if (!SDL_Init(SDL_INIT_EVENTS)) return 3;
#endif
#ifdef _WIN32
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
#else
    const auto GetCurrentProcessId = [] { return static_cast<unsigned long>(getpid()); };
#endif
    std::printf("{\"probe\":\"metadata\",\"pid\":%lu,\"source_channels\":6,\"signals\":\"silence only\",\"limitation\":\"endpoint matrix verification; no physical speaker isolation or discrete7.1 source claim\"}\n", GetCurrentProcessId());
    if (!audio::OpenOutput()) {
        auto status=audio::GetOutputStatus();
        std::printf("{\"probe\":\"open\",\"ready\":false,\"error\":%ld}\n", long(status.error));
#ifdef _WIN32
        if (SUCCEEDED(com)) CoUninitialize();
#endif
        return 2;
    }
    float silence[256*audio::kChannels]{};
    bool ok=true;
    for (uint32_t mode : {audio::kOutputAuto,audio::kOutputStereo,audio::kOutputSurround,
                          audio::kOutputSurround71,audio::kOutputMono,audio::kOutputAuto}) {
        audio::SetOutputMode(mode); audio::Submit(silence,256); Sleep(20);
        auto status=audio::GetOutputStatus();
        auto planned=audio::OutputRouting(mode,status.device_mask,status.device_channels);
        std::vector<float> actual(planned.matrix.size());
        if (!actual.empty()) {
#ifdef _WIN32
            audio::g_device->voice->GetOutputMatrix(audio::g_device->master, audio::kChannels, status.device_channels, actual.data());
#else
            FAudioVoice_GetOutputMatrix(audio::g_device->voice, audio::g_device->master, audio::kChannels, status.device_channels, actual.data());
#endif
        }
        bool verified=status.ready && !status.pending && status.error==0 && !actual.empty();
        for (size_t i=0;i<actual.size();++i) verified=verified && std::abs(actual[i]-planned.matrix[i])<0.000001f;
        ok=ok&&verified;
        std::printf("{\"probe\":\"mode\",\"requested\":%u,\"active\":%u,\"channels\":%u,\"mask\":%u,\"expanded\":%s,\"fallback\":%s,\"matrix_verified\":%s,\"matrix\":[",
                    mode,status.active_mode,status.device_channels,status.device_mask,status.expanded?"true":"false",
                    status.fallback?"true":"false",verified?"true":"false");
        for (size_t i=0;i<actual.size();++i) std::printf("%s%.7g",i?",":"",actual[i]);
        std::puts("]}");
    }
    audio::SetPaused(true); audio::Submit(silence,256);
    uint32_t before=audio::QueuedBuffers(); Sleep(20); uint32_t during=audio::QueuedBuffers();
    audio::SetPaused(false); Sleep(60); uint32_t after=audio::QueuedBuffers();
    bool paused=before>0 && during==before && after==0;
    ok=ok&&paused;
    std::printf("{\"probe\":\"pause_resume\",\"before\":%u,\"paused\":%u,\"after\":%u,\"verified\":%s}\n",before,during,after,paused?"true":"false");
    // A simulated critical-error callback exercises real destruction/recreation while paused.
    audio::SetPaused(true);
#ifdef _WIN32
    audio::g_device->OnCriticalError(XAUDIO2_E_DEVICE_INVALIDATED);
#else
    audio::g_device->OnCriticalError(audio::g_device, FAUDIO_E_DEVICE_INVALIDATED);
#endif
    audio::QueuedBuffers(); audio::Submit(silence,256); Sleep(20);
    auto recovered=audio::GetOutputStatus();
    bool recovery=recovered.ready && recovered.error==0 && audio::QueuedBuffers()>0;
    audio::SetPaused(false); Sleep(60); recovery=recovery && audio::QueuedBuffers()==0; ok=ok&&recovery;
    std::printf("{\"probe\":\"simulated_device_error\",\"verified\":%s,\"actual_unplug_test\":false}\n",recovery?"true":"false");
    { std::lock_guard lock(audio::g_lock); delete audio::g_device; audio::g_device=nullptr; audio::g_started=false; }
#ifdef C2_AUDIO_WITH_SDL3
    SDL_Quit();
#endif
#ifdef _WIN32
    if (SUCCEEDED(com)) CoUninitialize();
#endif
    std::printf("{\"probe\":\"result\",\"passed\":%s}\n",ok?"true":"false");
    return ok?0:1;
}
