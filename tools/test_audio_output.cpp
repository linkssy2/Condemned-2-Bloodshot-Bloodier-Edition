#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../sdk/runtime/audio/xaudio2.cpp"
namespace logx { void Write(Level, const char*, ...) {} }
namespace {
unsigned checks = 0;
void Check(bool ok, const char* label) {
    ++checks;
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", label); std::exit(1); }
}
bool Near(float a, float b) { return std::abs(a - b) < 0.00001f; }
}
int main() {
    using namespace audio;
    Check(kOutputAuto==0 && kOutputStereo==1 && kOutputSurround==2 && kOutputMono==3 && kOutputSurround71==4,
          "persisted output IDs remain compatible");
    constexpr DWORD stereo = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    constexpr DWORD back51 = kFront | kBack, side51 = kFront | kSide, surround71 = kFront | kBack | kSide;
    struct Case { uint32_t mode; DWORD mask; uint32_t channels, active; bool expanded, fallback; };
    for (auto c : {
        Case{kOutputAuto,stereo,2,kOutputStereo,false,false},
        Case{kOutputAuto,back51,6,kOutputSurround,false,false},
        Case{kOutputAuto,side51,6,kOutputSurround,false,false},
        Case{kOutputAuto,surround71,8,kOutputSurround71,true,false},
        Case{kOutputSurround71,surround71,8,kOutputSurround71,true,false},
        Case{kOutputSurround71,back51,6,kOutputSurround,false,true},
        Case{kOutputSurround71,side51,6,kOutputSurround,false,true},
        Case{kOutputSurround71,stereo,2,kOutputStereo,false,true},
        Case{kOutputSurround,stereo,2,kOutputStereo,false,true},
        Case{kOutputSurround,surround71,8,kOutputSurround,false,false},
        Case{kOutputStereo,surround71,8,kOutputStereo,false,false},
        Case{kOutputMono,surround71,8,kOutputMono,false,false},
        Case{kOutputAuto,SPEAKER_FRONT_CENTER,1,kOutputMono,false,false},
        Case{kOutputSurround71,SPEAKER_FRONT_CENTER,1,kOutputMono,false,true},
        Case{kOutputAuto,0,8,kOutputStereo,false,false},
        Case{kOutputAuto,0xFF,8,kOutputSurround,false,false},
        Case{kOutputSurround71,0xFF,8,kOutputSurround,false,true},
        Case{kOutputSurround71,surround71,2,kOutputStereo,false,true},
    }) {
        auto plan=OutputRouting(c.mode,c.mask,c.channels);
        Check(plan.active==c.active && plan.expanded==c.expanded && plan.fallback==c.fallback,"mode and endpoint fallback selection");
        Check(plan.matrix.size()==c.channels*kChannels,"matrix dimensions match real source and destination counts");
        Check(std::all_of(plan.matrix.begin(),plan.matrix.end(),[](float v){return std::isfinite(v)&&v>=0&&v<=1;}),"routing coefficients finite and bounded");
    }
    auto expanded=OutputRouting(kOutputSurround71,surround71,8);
    for (unsigned source=0; source<6; ++source) {
        float energy=0;
        for (unsigned output=0; output<8; ++output) {
            float expected=source<4 && source==output ? 1.f :
                source==4 && (output==4 || output==6) ? kSurroundSplit :
                source==5 && (output==5 || output==7) ? kSurroundSplit : 0.f;
            float actual=expanded.matrix[output*6+source];
            Check(Near(actual,expected),"7.1 channel impulse stays on correct speaker side");
            energy+=actual*actual;
        }
        Check(Near(energy,1),"7.1 expansion preserves each source channel power");
    }
    for (DWORD mask : {back51,side51}) {
        auto plan=OutputRouting(kOutputSurround,mask,6);
        for (unsigned out=0;out<6;++out) for(unsigned source=0;source<6;++source)
            Check(plan.matrix[out*6+source]==float(out==source),"5.1 back and side endpoints retain all six discrete source channels");
    }
    auto plain51=OutputRouting(kOutputSurround,surround71,8);
    Check(plain51.matrix[4*6+4]==1 && plain51.matrix[5*6+5]==1 && plain51.matrix[6*6+4]==0 && plain51.matrix[7*6+5]==0,
          "explicit 5.1 does not silently enable surround expansion");
    auto folded=OutputRouting(kOutputStereo,stereo,2);
    const float expected_stereo[]{1,0,.7071f,0,.7071f,0, 0,1,.7071f,0,0,.7071f};
    for (unsigned i=0;i<12;++i) Check(Near(folded.matrix[i],expected_stereo[i]),"stereo downmix preserves front, folds center/surround, omits sub");
    auto mono=OutputRouting(kOutputMono,SPEAKER_FRONT_CENTER,1);
    Check(Near(mono.matrix[0],.5f)&&Near(mono.matrix[1],.5f)&&Near(mono.matrix[2],.7071f)&&
          mono.matrix[3]==0&&Near(mono.matrix[4],.35355f)&&Near(mono.matrix[5],.35355f),"mono is average of stereo fold");
    auto unusual=OutputRouting(kOutputStereo,SPEAKER_FRONT_CENTER|SPEAKER_LOW_FREQUENCY,2);
    Check(unusual.matrix[0]>.0f && std::all_of(unusual.matrix.begin()+6,unusual.matrix.end(),[](float v){return v==0;}),
          "frontless endpoint never sends audible fold into LFE");
    Check(OutputRouting(kOutputSurround71,0,0).matrix.empty() && OutputRouting(kOutputSurround71,0,65).matrix.empty(),
          "invalid endpoint channel counts rejected");
    SetOutputMode(kOutputSurround71);
    auto state=GetOutputStatus(); Check(state.requested_mode==kOutputSurround71 && state.pending && !state.ready,"requested mode exposed before output exists");
    SetOutputMode(999); Check(GetOutputStatus().requested_mode==kOutputAuto,"invalid requested mode becomes Auto");
    Device detached;
#ifdef _WIN32
    detached.OnCriticalError(E_FAIL);
    Check(detached.critical.load()==E_FAIL,"engine callback records failure without device or lock work");
#else
    detached.OnCriticalError(&detached, 0x80004005u);
    Check(detached.critical.load()==int32_t(0x80004005u),"engine callback records failure without device or lock work");
#endif
    std::printf("PASS: %u output routing assertions; discrete5.1, expanded7.1, downmix, masks, fallback and status; no device opened\n",checks);
}
