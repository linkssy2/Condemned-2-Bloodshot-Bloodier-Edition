// Production diagnostics against isolated guest memory; never a game process.
#include <array>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "xdk/hle.h"
namespace {
std::array<uint8_t,12288> memory;
std::vector<std::string> logs;
unsigned checks=0,reads=0;
uint32_t missing_page=UINT32_MAX;
constexpr uint32_t stack=0xF80;
}
namespace kernel { uint8_t* g_base=memory.data(); }
namespace mem { bool IsCommitted(uint32_t a) {++reads;return a<memory.size()&&(a&~4095u)!=missing_page;} }
namespace logx { void Write(Level,const char* format,...) {char buffer[1024];va_list args;va_start(args,format);std::vsnprintf(buffer,sizeof(buffer),format,args);va_end(args);logs.emplace_back(buffer);} }
#include "../src/game/melee_trace.cpp"
namespace {
void Check(bool value,const char* reason) {++checks;if(!value){std::fprintf(stderr,"FAIL: %s\n",reason);std::exit(1);} }
void Observe(void(*fn)(PPCContext&,uint8_t*),PPCContext& ctx) {
    const auto before=memory;const auto registers=ctx;fn(ctx,kernel::g_base);
    Check(memory==before,"diagnostic preserves all guest memory");
    Check(std::memcmp(&ctx,&registers,sizeof(ctx))==0,"diagnostic preserves full PPC context");
}
void ExactImage() {
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"exact own TU image available");
    constexpr std::pair<uint32_t,uint32_t> words[]={
        {0x823AD2F8,0x80810080},{0x823AD310,0x4BFF8FD1},
        {0x823A62FC,0x3D60820A},{0x823A63C4,0x39600007},{0x823A63E4,0x916100D8},
        {0x823A6478,0x38A10060},{0x823A647C,0x388100C0},{0x823A6490,0x816B0094},
        {0x823A6498,0x4E800421},{0x823A649C,0x546B063E},{0x823A64A4,0x419A00A0},
        {0x823A64C4,0x2B030056},{0x823A64F0,0x2F0B0002},
        {0x823A64F8,0x38610060},{0x823A64FC,0x483103C5},{0x823A6500,0x3D608296},
        {0x823A6530,0x38C1006C},{0x823A6534,0x80630210},{0x823A6538,0x38A10060},{0x823A653C,0x7FE4FB78},{0x823A6540,0x4BF87BF1},
        {0x82543A28,0x7D8802A6},{0x82543BBC,0x2B030000}};
    for(auto [at,word]:words){uint8_t bytes[4];image.seekg(8ull+at-0x82000000);image.read(reinterpret_cast<char*>(bytes),4);Check(bool(image)&&ppc_ld32(bytes)==word,"native event, query/result, filters and FX hook words match exact TU");}
    std::ifstream file("config/native_melee_trace.toml");std::string config((std::istreambuf_iterator<char>(file)),{});
    for(const char* item:{"0x823A62FC","TraceMeleeImpactEvent","0x823A6540","TraceMeleeImpactEffect","regs = [\"r3\", \"r4\"]"})Check(config.find(item)!=std::string::npos,"trace config exports correct addresses and consumed registers");
    std::ifstream wall_file("config/native_wall_melee.toml");std::string wall((std::istreambuf_iterator<char>(wall_file)),{});
    for(const char* item:{"0x823A649C","CompleteWallMeleeQuery","0x823A6500","CompleteWallMeleeSurface","regs = [\"r1\", \"r3\", \"r30\"]"})Check(wall.find(item)!=std::string::npos,"query and surface observations route through the wall wrappers");
    Check(config.find("at = 0x823A649C")==std::string::npos&&config.find("at = 0x823A6500")==std::string::npos,"no duplicate query/surface trace hooks");
    for(const char* item:{"0x82543A28","TraceMeleePhysicsContact","regs = [\"r3\", \"r4\", \"r5\", \"r6\", \"r8\", \"r9\"]","0x82543BBC","TraceMeleePhysicsResolved","regs = [\"r1\", \"r3\", \"r30\"]"})Check(config.find(item)!=std::string::npos,"capsule trace config preserves exact callback arguments");
}
void PhysicsContact(bool enabled,PPCContext& ctx) {
    const auto initial=logs.size();
    constexpr uint32_t record=0x2100,controller=0x2800,point=0x2900,normal=0x2920;
    ctx.r[3]=0x41000000;ctx.r[4]=0x42000000;ctx.r[5]=point;ctx.r[6]=normal;ctx.r[8]=0x2A00;ctx.r[9]=record;
    kernel::W8(record+16,3);kernel::W32(record+20,47);kernel::W32(record+48,8);
    kernel::W32(record+76,0x41000000);kernel::W32(record+108,controller);
    kernel::W32(controller+24,0x43000000);kernel::W32(controller-848,0x82030FD4);kernel::W32(controller-844,0x43000000);
    for(unsigned i=0;i<3;++i){kernel::W32(point+4*i,std::bit_cast<uint32_t>(float(i+1)));kernel::W32(normal+4*i,std::bit_cast<uint32_t>(i==0?-1.0f:0.0f));}
    Observe(TraceMeleePhysicsContact,ctx);
    if(enabled)Check(logs.size()==initial+3&&logs[initial+1].find("tracker=3 clip=47 attack=8 attacker_body=41000000 controller=00002800 owner=43000000 server_player=1")!=std::string::npos&&logs.back().find("point=(1.000,2.000,3.000) input_normal=(-1.000,0.000,0.000)")!=std::string::npos,"capsule entry reports exact native payload and strong server owner proof");
    ctx.r[1]=stack;ctx.r[3]=0;ctx.r[30]=0x42000000;kernel::W32(stack+100,0);
    for(unsigned i=0;i<3;++i)kernel::W32(stack+104+i*4,std::bit_cast<uint32_t>(i==0?1.0f:0.0f));
    Observe(TraceMeleePhysicsResolved,ctx);
    if(enabled)Check(logs.back().find("resolved object=00000000 other_body=42000000 group=0 normal=(1.000,0.000,0.000)")!=std::string::npos,"null world owner contact remains observable with native oriented normal");
    kernel::W32(controller-844,0x44000000);Observe(TraceMeleePhysicsContact,ctx);
    if(enabled)Check(logs[logs.size()-2].find("server_player=0")!=std::string::npos,"mismatched player owner never reported as proven");
    for(uint32_t bad:{0u,0xFFFFFFF0u}){ctx.r[9]=bad;ctx.r[5]=bad;Observe(TraceMeleePhysicsContact,ctx);if(enabled)Check(logs.back().find("point/normal unreadable")!=std::string::npos&&logs[logs.size()-2].find("record unreadable")!=std::string::npos,"null/overflow capsule pointers safely observed");}
    ctx.r[9]=record;ctx.r[5]=point;missing_page=0x2000;Observe(TraceMeleePhysicsContact,ctx);missing_page=UINT32_MAX;
    if(enabled)Check(logs[logs.size()-2].find("record unreadable")!=std::string::npos,"uncommitted capsule record not read");
    ctx.r[1]=0;Observe(TraceMeleePhysicsResolved,ctx);if(enabled)Check(logs.back().find("resolved stack unreadable")!=std::string::npos,"bad resolved frame safely skipped");ctx.r[1]=stack;
    if(enabled){
        for(unsigned i=contacts.load();i<kMaxContacts;++i)Observe(TraceMeleePhysicsContact,ctx);
        kernel::W32(controller-844,0x43000000);ctx.r[9]=record;ctx.r[5]=point;
        target_contacts.store(0);recent_targets={};recent_target_cursor=0;
        ctx.r[3]=0x2300;kernel::W32(0x2300,0x82005A78);kernel::W8(0x2310,2);
        kernel::W32(0x233C,0x31);kernel::W16(0x2312,91);kernel::W32(0x2338,0);
        const auto before_repeats=logs.size();
        for(unsigned i=0;i<600;++i){Observe(TraceMeleePhysicsContact,ctx);Observe(TraceMeleePhysicsResolved,ctx);}
        Check(target_contacts.load()==1&&logs.size()==before_repeats+1,
              "600 repeated solver contacts on one wall consume only one distinct-target slot");
        Check(logs.back().find("resource=00000000")!=std::string::npos&&logs.back().find("flags0=00000031 net=91")!=std::string::npos,
              "world resource is not read as a model and true native ray/solid flags are recorded");
        ctx.r[3]=0x2400;kernel::W32(0x2400,0x820054D0);kernel::W8(0x2410,1);
        kernel::W32(0x243C,0x21);kernel::W16(0x2412,92);kernel::W32(0x24EC,0x40123450);
        kernel::W32(0x2438,0x2500);kernel::W32(0x250C,0x2700);kernel::W32(0x2700,0x82010000);kernel::W32(0x2704,0x2400);
        Observe(TraceMeleePhysicsContact,ctx);Observe(TraceMeleePhysicsResolved,ctx);
        Check(target_contacts.load()==2&&logs.back().find("flags0=00000021 net=92 instance=00002700 class_vtable=82010000")!=std::string::npos,
              "later prop retains diagnostic budget and captures validated native server class identity at impact");
        kernel::W16(0x2412,93);Observe(TraceMeleePhysicsContact,ctx);Observe(TraceMeleePhysicsResolved,ctx);
        Check(target_contacts.load()==3,"a reused handle with a new network identity is recorded again");
        recent_targets={};recent_target_cursor=0;
        target_contacts.store(kMaxContacts-1);
        const auto count_before_self=logs.size();
        ctx.r[3]=0x43000000;
        for(unsigned i=0;i<4;++i){Observe(TraceMeleePhysicsContact,ctx);Observe(TraceMeleePhysicsResolved,ctx);}
        Check(logs.size()==count_before_self&&target_contacts.load()==kMaxContacts-1,"self hits do not exhaust the independent target-contact budget");
        ctx.r[3]=0;
        for(unsigned i=0;i<4;++i){Observe(TraceMeleePhysicsContact,ctx);Observe(TraceMeleePhysicsResolved,ctx);}
        Check(logs.size()==count_before_self&&target_contacts.load()==kMaxContacts-1,"ownerless world contacts stay in raw trace and do not exhaust the prop-target budget");
        ctx.r[3]=0x2300;kernel::W32(0x2300,0x820054D0);kernel::W8(0x2310,1);kernel::W32(0x23EC,0x40123450);
        Observe(TraceMeleePhysicsContact,ctx);Observe(TraceMeleePhysicsResolved,ctx);
        Check(logs.back().find("melee target: event=512 owner=43000000 object=00002300 vtable=820054D0 type=1 resource=40123450")!=std::string::npos,
              "actual non-self model metadata remains observable after raw-contact budget exhaustion");
        const auto count=logs.size();const auto read_count=reads;
        for(unsigned i=0;i<50;++i){Observe(TraceMeleePhysicsContact,ctx);Observe(TraceMeleePhysicsResolved,ctx);}
        Check(logs.size()==count&&reads==read_count,"capsule diagnostic stops logging and reading after both bounded budgets exhaust");
    }
}
}
int main(int argc,char** argv) {
    const bool enabled=argc>1&&std::string(argv[1])=="enabled";_putenv_s("C2_MELEE_TRACE",enabled?"1":"0");
    ExactImage();memory.fill(0x5A);PPCContext ctx;std::memset(&ctx,0xA5,sizeof(ctx));ctx.r[1]=stack;ctx.r[3]=0x40102030;
    kernel::W32(stack+0xD8,7);kernel::W32(stack+0x7C,0x40123450);
    for(unsigned off:{0x60u,0x64u,0x68u,0x6Cu,0x70u,0x74u,0xC0u,0xC4u,0xC8u,0xCCu,0xD0u,0xD4u})kernel::W32(stack+off,std::bit_cast<uint32_t>(float(off)));
    Observe(TraceMeleeImpactEvent,ctx);ctx.r[3]=0;Observe(TraceMeleeImpactQuery,ctx);
    if(enabled)Check(logs.size()==2&&logs.back().find("hit=0 flags=00000007 start=(192.000,196.000,200.000) end=(204.000,208.000,212.000)")!=std::string::npos,"native ray miss records exact endian coordinates/flags without false contact");
    ctx.r[3]=0x10001;Observe(TraceMeleeImpactQuery,ctx);
    if(enabled)Check(logs.size()==4&&logs[2].find("hit=1")!=std::string::npos&&logs[3].find("object=40123450 point=(96.000,100.000,104.000)")!=std::string::npos,"native low-byte hit and exact contact output retained");
    ctx.r[3]=17;Observe(TraceMeleeImpactSurface,ctx);ctx.r[3]=0x41111110;ctx.r[4]=0x42222220;Observe(TraceMeleeImpactEffect,ctx);
    if(enabled)Check(logs.back().find("weapon_record=41111110 surface_record=42222220")!=std::string::npos,"FX dispatch and resolved native surface are separate observations");
    kernel::W32(stack+0x7C,0x2300);kernel::W32(0x2300,0x820054D0);kernel::W8(0x2310,1);
    kernel::W16(0x2344,0x20);kernel::W16(0x2346,0x400);kernel::W32(0x23EC,0x40123450);
    ctx.r[3]=1;Observe(TraceMeleeImpactQuery,ctx);
    if(enabled)Check(logs.back().find("object type=1 vtable=820054D0 flags=0020/0400 resource=40123450")!=std::string::npos,
        "ray-contact identity is captured at impact before native type policy can reject it");
    for(unsigned bad:{0u,0xFFFFFFF0u}){ctx.r[1]=bad;Observe(TraceMeleeImpactQuery,ctx);if(enabled)Check(logs.back().find("stack unreadable")!=std::string::npos,"null/overflow stack rejected");}
    ctx.r[1]=stack;missing_page=0x1000;Observe(TraceMeleeImpactQuery,ctx);if(enabled)Check(logs.back().find("stack unreadable")!=std::string::npos,"cross-page unreadable query rejected before guest reads");missing_page=UINT32_MAX;
    PhysicsContact(enabled,ctx);
    if(enabled){for(unsigned i=1;i<kMaxEvents;++i)Observe(TraceMeleeImpactEvent,ctx);const auto count=logs.size();for(unsigned i=0;i<100;++i){Observe(TraceMeleeImpactEvent,ctx);Observe(TraceMeleeImpactQuery,ctx);Observe(TraceMeleeImpactSurface,ctx);Observe(TraceMeleeImpactEffect,ctx);}Check(logs.size()==count,"all stages stop after256 events; no per-frame log flood");}
    else Check(logs.empty()&&reads==0,"disabled diagnostic does no logging or guest-memory validation/read");
    std::printf("PASS: %u production melee-trace checks (%s); exact TU + full guest/context invariance\n",checks,enabled?"enabled":"disabled");
}
