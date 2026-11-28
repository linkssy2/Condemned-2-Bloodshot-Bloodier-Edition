#include "xdk/hle.h"
#include "common/graphics_settings.h"
#include <atomic>
#include <bit>

PPC_EXTERN_FUNC(__imp__sub_821425C0);
namespace {
bool Range(uint32_t address,uint32_t size) {
    if(!kernel::g_base||!address||address>UINT32_MAX-size)return false;
    for(uint64_t at=address;at<uint64_t(address)+size;at=(at&~uint64_t(4095))+4096)
        if(!mem::IsCommitted(uint32_t(at)))return false;
    return mem::IsCommitted(address+size-1);
}
uint32_t GrainValue(const PPCContext& ctx) {
    const uint32_t parameter=uint32_t(ctx.r[3]);
    if((parameter&3)||!Range(parameter,24)||kernel::R32(parameter)!=0x8209359C||kernel::R32(parameter+12)!=4)return 0;
    const uint32_t descriptor=kernel::R32(parameter+4);
    constexpr char name[]="k_fFilmGrain";
    if((descriptor&3)||!Range(descriptor,4+sizeof(name))||kernel::R16(descriptor)!=5||
       std::memcmp(kernel::g_base+descriptor+4,name,sizeof(name)))return 0;
    const uint32_t value=kernel::R32(parameter+20);
    if((value&3)||!Range(value,4)||!Range(0x829708A0,4))return 0;
    const uint32_t shader=kernel::R32(0x829708A0),index=uint32_t(ctx.r[5])&65535;
    if((shader&3)||!Range(shader,52)||index>=kernel::R16(shader+40))return 0;
    const uint32_t table=kernel::R32(shader+36);
    const uint64_t entry=uint64_t(table)+index*20;
    if(!table||(table&3)||entry>UINT32_MAX||!Range(uint32_t(entry),20)||
       kernel::R32(uint32_t(entry)+4)!=5||kernel::R32(uint32_t(entry)+12)!=0x82136460)return 0;
    return value;
}
}

// TU 0x201 material parameter upload. The verified scalar setter loads the
// value at 8213647C and copies it into effect constants at 821364E8. Restore
// the authored value immediately; scripts, grading and noise scale stay native.
PPC_FUNC(sub_821425C0) {
    const uint32_t value=GrainValue(ctx);
    if(!value){__imp__sub_821425C0(ctx,base);return;}
    const bool enabled=condemned2::FilmGrainEnabled();
    const uint32_t native=kernel::R32(value);
    struct Restore {
        uint32_t address,bits;
        ~Restore(){if(address)kernel::W32(address,bits);}
    } restore{enabled?0:value,native};
    if(!enabled)kernel::W32(value,0);
    static std::atomic<int> previous{-1};
    static std::atomic<unsigned> logs{0};
    if(previous.exchange(int(enabled))!=int(enabled)&&logs.fetch_add(1)<16)
        LOGR("film grain: requested=%u native=%.6f effective=%.6f",unsigned(enabled),
             double(std::bit_cast<float>(native)),enabled?double(std::bit_cast<float>(native)):0.);
    __imp__sub_821425C0(ctx,base);
}
