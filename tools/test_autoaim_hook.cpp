// Production hook plus exact supplied TU instructions. No game or save access.
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include "xdk/hle.h"
namespace { bool enabled=true;unsigned checks=0,logs=0; }
namespace condemned2 { bool AutoAimEnabled(){return enabled;} }
namespace logx { void Write(Level,const char*,...){++logs;} }
#include "../src/game/autoaim_hooks.cpp"
namespace {
void Check(bool value,const char* label){++checks;if(!value){std::fprintf(stderr,"FAIL: %s\n",label);std::exit(1);}}
std::ifstream image;
uint32_t Word(uint32_t address){uint8_t b[4]{};image.seekg(8ull+address-0x82000000);image.read(reinterpret_cast<char*>(b),4);Check(bool(image),"exact image word available");return ppc_ld32(b);}
bool NativeSkipsCorrection(const PPCContext& ctx){
    // Decode the actual fcmpu/BEQ operand fields and destination from the image.
    const auto compare=Word(0x823B613C),branch=Word(0x823B6140);
    Check((compare>>26)==63&&((compare>>1)&1023)==0,"native floating comparison");
    const unsigned left=(compare>>16)&31,right=(compare>>11)&31;
    Check(((compare>>23)&7)==6&&((branch>>21)&31)==12&&((branch>>16)&31)==26,"native branch tests CR6 equality");
    const auto destination=uint32_t(0x823B6140+int16_t(branch&0xfffc));
    Check(destination==0x823B63DC,"no-correction branch reaches shared success/epilogue");
    return ctx.f[left]==ctx.f[right];
}
void Gate(bool requested,double maximum,double zero=0){
    enabled=requested;PPCContext ctx,wanted;std::memset(&ctx,0xA5,sizeof(ctx));ctx.f[26]=maximum;ctx.f[29]=zero;
    std::memcpy(&wanted,&ctx,sizeof(ctx));if(!requested)wanted.f[26]=zero;
    std::array<uint8_t,256> memory;memory.fill(0x5A);const auto before=memory;
    ApplyAutoAimSetting(ctx,memory.data());
    Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"all context bits except disabled maximum remain native");
    Check(memory==before,"manual aim vectors, weapon data, targets and guest memory are untouched");
    Check(NativeSkipsCorrection(ctx)==(!requested||maximum==zero),"actual native gate skips assist only when disabled or already zero");
}
bool NativeFocusExits(const PPCContext& ctx) {
    const auto compare=Word(0x82340E78),branch=Word(0x82340E7C);
    Check((compare>>26)==10&&((compare>>16)&31)==11&&(compare&65535)==0,"melee camera compares its private r11 boolean to zero");
    Check(((compare>>23)&7)==6&&((branch>>21)&31)==12&&((branch>>16)&31)==26,"melee focus native BEQ uses CR6 equality");
    Check(uint32_t(0x82340E7C+int16_t(branch&0xfffc))==0x823411EC,"disabled melee focus reaches original epilogue before camera writes");
    return uint32_t(ctx.r[(compare>>16)&31])==0;
}
void MeleeFocus(bool requested,uint64_t held) {
    enabled=requested;PPCContext ctx,wanted;std::memset(&ctx,0xB6,sizeof(ctx));ctx.r[11]=held;
    std::memcpy(&wanted,&ctx,sizeof(ctx));if(!requested)wanted.r[11]=0;
    std::array<uint8_t,256> memory;memory.fill(0x6B);const auto before=memory;
    ApplyMeleeFocusSetting(ctx,memory.data());
    Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"focus hook changes only private condition, preserving all camera/manual context");
    Check(memory==before,"melee focus does not clear target handles, attacks, collision or special-move state");
    Check(NativeFocusExits(ctx)==(!requested||held==0),"Off follows native no-camera-lock branch even with focus held and target present");
}
using Hook=void(*)(PPCContext&,uint8_t*);
void Scalar(Hook hook,bool requested,double native,double neutral) {
    enabled=requested;PPCContext ctx,wanted;std::memset(&ctx,0xC7,sizeof(ctx));ctx.f[1]=native;
    std::memcpy(&wanted,&ctx,sizeof(ctx));if(!requested)wanted.f[1]=neutral;
    std::array<uint8_t,256> memory;memory.fill(0x7C);const auto before=memory;
    hook(ctx,memory.data());
    Check(std::memcmp(&ctx,&wanted,sizeof(ctx))==0,"soft-lock override changes only current scalar read result");
    Check(memory==before,"weapon database, manual axes and target state stay untouched");
    if(!requested)Check(ctx.f[1]==neutral,"disabled scalar is the native no-assistance value");
}
void NativeNeutralMath() {
    // Replay the decoded native dataflow where the scalar is consumed.
    PPCContext ctx{};enabled=false;
    for(Hook hook:{ApplySoftLockPitchSetting,ApplySoftLockYawSetting}) {
        ctx.f[1]=.25;hook(ctx,nullptr);
        // 8230A924/960 copies f1 to f4, while f5 is the native one.
        // 82303800 chooses f4/f5 or interpolates them at 8230386C..74.
        for(double weight:{0.,.25,.5,1.}) {
            const double factor=(1-weight)*ctx.f[1]+weight;
            Check(factor==1,"turn damping neutral preserves manual input at all target distances");
        }
    }
    ctx.f[1]=1;ApplyCircleStrafeSetting(ctx,nullptr);
    for(double manual:{-.25,0.,.25})for(double correction:{-1.,0.,1.})
        Check(std::fma(ctx.f[1],correction,manual)==manual,"circle-yaw native FMADD preserves manual yaw with zero assist");
    ctx.f[1]=.5;ApplyStrafingSoftLockSetting(ctx,nullptr);
    Check(1-ctx.f[1]==0,"strafe correction coefficient is zero at native identity1");
}
void ExactImage(){
    image.open("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"exact loaded TU image exists");
    uint32_t base=0;image.read(reinterpret_cast<char*>(&base),4);Check(base==0x82000000,"verified TU base");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x823114B4,0x38AB7FA4},{0x823114BC,0x386B5A68}, // AimAssistAngle.
        {0x823114FC,0x38AB7F84},{0x82311504,0x386B5A78}, // MaxPercent.
        {0x82311544,0x38AB7F64},{0x8231154C,0x386B5A70}, // MinPercent.
        {0x823B5B28,0xC3ABC238},{0x8209C238,0}, // f29 is the native zero.
        {0x823B5FEC,0x4BD8B6ED}, // Complete ordinary weapon basis before assist.
        {0x823B604C,0xFF400890},{0x823B6080,0xFF600890}, // Ordinary max/min.
        {0x823B609C,0x409A00A0},{0x823B60FC,0xFF400890},{0x823B6130,0xFF600890}, // Grenade override.
        {0x823B613C,0xFF1AE800},{0x823B6140,0x419A029C},
        {0x823B6144,0xFF1AD800},{0x823B6148,0x41980294}, // Native range guard stays intact.
        {0x823B62BC,0x40980120},{0x823B62C8,0x482F0711}, // Angle gate and native random blend amount.
        {0x823B62FC,0xD1BA0000},{0x823B6304,0xD19A0004},{0x823B630C,0xD01A0008}, // Only assist direction writes.
        {0x823B63DC,0x38600001},{0x823B63E0,0x382101C0},{0x823B63EC,0x481A5100}, // Original success/epilogue.
        {0x82341DE0,0x4BFFF041}, // Sole ordinary-camera call to melee focus.
        {0x82340E54,0x4BFC1F5D},{0x82340E60,0x419A038C}, // IsMeleeWeapon gate.
        {0x82340E68,0x3880001B},{0x82340E70,0x4800AFC1}, // Existing focus input query.
        {0x82340E74,0x546B063E},{0x82340E78,0x2B0B0000},{0x82340E7C,0x419A0370},
        {0x82340E84,0x386B0AC4},{0x82340E88,0x48037B51}, // Target remains owned by native tracker.
        {0x82340EB4,0x41990338}, // Manual yaw threshold remains native.
        {0x82341188,0x4BE1F211}, // Quaternion interpolation, followed only by camera quaternion writes.
        {0x823411D0,0xD1BF013C},{0x823411D8,0xD19F0138},{0x823411E0,0xD17F0140},{0x823411E8,0xD01F0144},
        {0x823411EC,0x38210100}, // Original no-focus epilogue.
        {0x8230A914,0x388B7BC8},{0x8230A920,0x480A6AF1},{0x8230A924,0xFC800890},
        {0x8230A94C,0x388B7BAC},{0x8230A95C,0x480A6AB5},{0x8230A960,0xFC800890},
        {0x8230AB30,0x388B7B98},{0x8230AB38,0x480A68D9},{0x8230AB44,0xEC0107FA},
        {0x82392398,0x388B8618},{0x8239239C,0x4801F075},{0x823923A0,0xFFE00890},
        {0x823923A4,0xFF1FE800},{0x823923A8,0x419A0098},{0x823923F0,0xED9DF828},
        {0x8230386C,0xEDAD0028},{0x82303870,0xEC0007F2},{0x82303874,0xEC2D07BA},
    };
    for(auto [address,word]:words)Check(Word(address)==word,"exact native CVar/basis/assist/return bytes");
    for(auto [address,name]:{std::pair{0x82017F84u,"AimAssistMaxPercent"},{0x82017F1Cu,"GrenadeAimAssistMaxPercent"}}){
        char text[40]{};image.seekg(8ull+address-base);image.read(text,std::strlen(name)+1);Check(std::strcmp(text,name)==0,"verified assistance parameter name");}
    std::ifstream config("config/native_autoaim.toml");std::string text((std::istreambuf_iterator<char>(config)),{});
    Check(text.find("at = 0x823B613C")!=std::string::npos&&text.find("regs = [\"f26\", \"f29\"]")!=std::string::npos,"hook spills both exact floating registers at the proven gate");
    Check(text.find("at = 0x82340E78")!=std::string::npos,"Auto aim Off reaches native melee camera focus gate, not only ranged direction");
    for(const char* at:{"0x8230A924","0x8230A960","0x8230AB3C","0x823923A0"})
        Check(text.find(std::string("at = ")+at)!=std::string::npos,"all native soft-lock scalar sites are wired");
}
}
int main(){
    ExactImage();
    for(bool value:{true,false})for(double native:{0.,.5,1.,-.25,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()})Gate(value,native);
    Gate(false,.5,-0.0);Gate(true,.5); // Re-enable preserves next native sample.
    const auto before=logs;Gate(true,.75);Check(logs==before,"native amount changes alone do not spam transition logs");
    for(unsigned i=0;i<40;++i)Gate(bool(i&1),1.);
    Check(logs==16,"option transition diagnostics remain bounded");
    _putenv_s("C2_INPUT_TRACE","1");
    for(bool value:{true,false})for(uint64_t held:{0ull,1ull,255ull})MeleeFocus(value,held);
    for(bool value:{true,false})for(double native:{0.,.25,1.,-1.,std::numeric_limits<double>::quiet_NaN()}) {
        Scalar(ApplySoftLockPitchSetting,value,native,1);
        Scalar(ApplySoftLockYawSetting,value,native,1);
        Scalar(ApplyCircleStrafeSetting,value,native,0);
        Scalar(ApplyStrafingSoftLockSetting,value,native,1);
    }
    NativeNeutralMath();
    for(unsigned i=0;i<40;++i)MeleeFocus(bool(i&1),1);
    const auto capped=logs;for(unsigned i=0;i<10;++i)MeleeFocus(bool(i&1),1);
    Check(logs==capped,"melee focus diagnostic remains bounded after repeated transitions");
    MeleeFocus(true,1);Scalar(ApplyCircleStrafeSetting,true,.75,0);
    std::printf("PASS: %u auto-aim checks; ranged/melee native gates, soft-lock identity and full-context preservation\n",checks);
}
