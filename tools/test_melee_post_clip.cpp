#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <array>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>
#include "xdk/hle.h"
namespace kernel {uint8_t* g_base=nullptr;}
namespace fixture {
unsigned checks=0,calls=0,variants=0;std::vector<uint32_t> pages;
constexpr uint32_t scratch=0x20000,context=0x30000,model=0x40000,list=0x50000,tree=0x51000,leaf=0x52000;
constexpr uint32_t name=0x53000,api=0x54000,table=0x55000,indexFn=0x82100000,lengthFn=0x82100004;
constexpr uint32_t fireName=0x56000;
bool badGroups=false,noMatch=false,badName=false,badIndexStatus=false,missingIndex=false,badLengthStatus=false;
bool conditional=false,badAuthored=false,wrongHand=false,missingPost=false,sameClip=false,invalidMetadata=false;
uint32_t hand=821,phase=848;
uint32_t action=478,weapon=28,missing=0,invalidVariant=UINT32_MAX,duration=700;
void Check(bool value,const char* message){++checks;if(!value){std::fprintf(stderr,"FAIL %u: %s\n",checks,message);std::exit(1);}}
void Commit(uint32_t at){Check(VirtualAlloc(kernel::g_base+at,4096,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated page");pages.push_back(at);}
}
namespace mem {bool IsCommitted(uint32_t at){return (at&~4095u)!=fixture::missing&&std::find(fixture::pages.begin(),fixture::pages.end(),at&~4095u)!=fixture::pages.end();}}
#include "game/melee_post_clip.h"
namespace fixture {
struct Native {
    uint32_t data=scratch;
    uint32_t Call(uint32_t fn,std::initializer_list<uint32_t> arguments) {
        ++calls;const std::vector<uint32_t> a(arguments);
        if(fn==0x826E3430){
            Check(a.size()==2&&a[0]==data+512&&a[1]==data,"properties query uses private context copy");
            Check(kernel::R32(a[0]+12)==model,"clone retains model owner");
            kernel::W32(a[0]+344,0x12345678); // Native refresh must not touch the real context.
            for(unsigned i=0;i<18;++i){kernel::W32(data+i*8,i);kernel::W32(data+i*8+4,50+i);}
            kernel::W32(data+4,action);kernel::W32(data+108,weapon);
            if(conditional){kernel::W32(data+60,hand);kernel::W32(data+68,phase);}
            if(badGroups)kernel::W32(data+24,9);return 0;
        }
        if(fn==0x82706C60){
            Check(a.size()==3&&a[0]==tree&&a[1]==leaf&&a[2]==data,"native property-tree lookup ABI");
            for(unsigned i=0;i<18;++i)Check(kernel::R32(data+i*8)==i&&kernel::R32(data+i*8+4)==
                (i==0?(conditional?0:544):i==13?weapon:conditional&&i==7?hand:conditional&&i==8?kernel::R32(data+68):50+i),"Post lookup preserves hand/type and all unrelated properties");
            if(conditional)Check(kernel::R32(data+68)==848||kernel::R32(data+68)==849,"conditional query changes only Main to Post phase");
            return noMatch||(conditional&&missingPost&&kernel::R32(data+68)==849)?0:leaf;
        }
        if(fn==0x82706968){
            Check(a.size()==4&&a[0]==tree&&a[1]==data&&a[2]==data+392&&a[3]==0,"native selection gets private explicit choice");
            const uint32_t choice=kernel::R32(a[2]);Check(choice<kernel::R16(leaf+4),"valid choice avoids global RNG");++variants;
            if(conditional)return hand==821?(kernel::R32(data+68)==848?108:109):(kernel::R32(data+68)==848?113:99);
            return 100+choice;
        }
        if(fn==0x827064B8){
            Check(conditional&&a.size()==3&&a[0]==tree&&a[2]==data+208,"read actual authored animation properties into separate private output");
            const bool fire=a[1]==108||a[1]==113;Check(fire||a[1]==109||a[1]==99,"captured native conditional tree record index");
            // Actual records from conditional-punch-metadata-fixture.json;
            // tree record indices are intentionally distinct from model indices.
            if(invalidMetadata)return 0; // Native invalid row does not touch output.
            for(unsigned i=0;i<18;++i){Check(kernel::R32(a[2]+i*8)==i,"metadata reset retains initialized group IDs");kernel::W32(a[2]+i*8+4,0);}
            for(unsigned i:{5u,6u,10u,11u,12u,15u,16u,17u})kernel::W32(a[2]+i*8+4,1);
            kernel::W32(a[2]+60,wrongHand?hand+1:hand);kernel::W32(a[2]+68,badAuthored?1:fire?848:849);kernel::W32(a[2]+108,14);return 1;
        }
        if(fn==0x82706780){Check(a.size()==3&&a[0]==tree&&a[2]==0,"native selected animation name ABI");
            if(conditional)return badName?0:(a[1]==108||a[1]==113?fireName:name);
            Check(a[1]>=100&&a[1]<164,"bounded authored animation index");return badName?0:name+(a[1]-100)*64;}
        if(fn==indexFn){Check(a.size()==4&&a[0]==api&&a[1]==model&&a[3]==data+384,"GetAnimIndex uses actual model and output pointer");
            kernel::W32(a[3],missingIndex?UINT32_MAX:conditional?(a[2]==fireName||sameClip?(hand==821?513:506):(hand==821?514:507)):20+(a[2]-name)/64);return badIndexStatus?1:0;}
        if(fn==lengthFn){Check(a.size()==4&&a[0]==api&&a[1]==model&&a[3]==data+388,"GetAnimLength millisecond output ABI");kernel::W32(a[3],a[2]-20==invalidVariant?0:duration);return badLengthStatus?1:0;}
        Check(false,"no fallback, mutation, playback or unrecognized native call");return 0;
    }
};
void Setup(){
    for(auto page:pages)std::memset(kernel::g_base+page,0,4096);
    calls=variants=0;badGroups=noMatch=badName=badIndexStatus=missingIndex=badLengthStatus=false;
    action=478;weapon=28;missing=0;duration=700;invalidVariant=UINT32_MAX;
    conditional=badAuthored=wrongHand=missingPost=sameClip=false,invalidMetadata=false;hand=821;phase=848;
    kernel::W32(context+12,model);kernel::W32(context+812,1);kernel::W32(context+868,list);kernel::W32(context+872,list+4);
    kernel::W8(model+16,1);kernel::W32(list,tree);kernel::W32(tree+116,leaf);kernel::W16(leaf+4,3);
    kernel::W32(0x829644F0,api);kernel::W32(api,table);kernel::W32(table+164,indexFn);kernel::W32(table+128,lengthFn);
    for(unsigned i=0;i<64;++i)std::snprintf(reinterpret_cast<char*>(kernel::g_base+name+i*64),64,"Pl_Atk_Pipe_Right_Post_%u",i);
}
bool Resolve(uint32_t& clip,uint32_t& ms,uint32_t currentFire=UINT32_MAX,uint32_t expectedWeapon=28){
    std::array<uint8_t,1024> before;std::memcpy(before.data(),kernel::g_base+context,before.size());
    Native n;const bool result=ResolveMeleePostClip(n,context,model,expectedWeapon,clip,ms,currentFire);
    Check(std::memcmp(before.data(),kernel::g_base+context,before.size())==0,"live context unchanged including refresh/cache/choice");
    if(!result)Check(clip==UINT32_MAX&&ms==0,"failures leave no usable animation result");
    return result;
}
}
int main(){using namespace fixture;
    kernel::g_base=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000000ull,MEM_RESERVE,PAGE_NOACCESS));Check(kernel::g_base!=nullptr,"reserve isolated guest image");
    for(uint32_t at:{scratch,context,model,list,tree,leaf,name,fireName,api,table,0x82100000u,0x82964000u})Commit(at);
    Setup();uint32_t clip=0,ms=0;Check(Resolve(clip,ms)&&clip==21&&ms==700&&variants==3,"all authored Post variants exist; current valid variation retained");
    Setup();kernel::W32(context+812,UINT32_MAX);Check(Resolve(clip,ms)&&clip==20&&variants==3,"invalid current choice uses deterministic validation only without RNG");
    for(unsigned which=0;which<13;++which){Setup();switch(which){
        case 0:badGroups=true;break;case 1:action=544;break;case 2:weapon=14;break;case 3:noMatch=true;break;
        case 4:badName=true;break;case 5:badIndexStatus=true;break;case 6:missingIndex=true;break;case 7:badLengthStatus=true;break;
        case 8:duration=0;break;case 9:duration=UINT32_MAX;break;case 10:invalidVariant=2;break;
        case 11:kernel::W16(leaf+4,65);break;case 12:kernel::W32(context+872,list+3);break;
    }Check(!Resolve(clip,ms),"invalid/missing native Post refuses withdrawal");}
    Setup();missing=context;Check(!Resolve(clip,ms)&&calls==0,"unreadable live context rejected before native calls");
    Setup();missing=scratch;Check(!Resolve(clip,ms)&&calls==0,"insufficient private stack rejected before writes");
    Setup();kernel::W32(context+12,0);Check(!Resolve(clip,ms)&&calls==0,"wrong model owner rejected");
    Setup();kernel::W8(model+16,0);Check(!Resolve(clip,ms)&&calls==0,"nonmodel handle rejected");
    const auto setupConditional=[](uint32_t which=821){Setup();conditional=true;action=0;weapon=14;hand=which;duration=hand==821?300:467;kernel::W16(leaf+4,1);kernel::W32(context+812,0);
        const char* fire=hand==821?"Pl_Atk_Hands_LeftJab_Fire":"Pl_Atk_Hands_Right_Fire";
        const char* post=hand==821?"Pl_Atk_Hands_LeftJab_Post":"Pl_Atk_Hands_Right_Post";
        std::strcpy(reinterpret_cast<char*>(kernel::g_base+fireName),fire);std::strcpy(reinterpret_cast<char*>(kernel::g_base+name),post);};
    for(unsigned h:{821u,822u}){setupConditional(h);Check(Resolve(clip,ms,h==821?513:506,14)&&clip==(h==821?514:507)&&ms==(h==821?300:467),"captured left/right fist metadata proves distinct Main-to-Post model clips with Action=None");}
    for(unsigned which=0;which<9;++which){setupConditional();switch(which){
        case 0:badAuthored=true;break;case 1:wrongHand=true;break;case 2:missingPost=true;break;case 3:sameClip=true;break;
        case 4:phase=849;break;case 5:action=478;break;case 6:duration=0;break;case 7:weapon=28;break;case 8:invalidMetadata=true;break;
    }Check(!Resolve(clip,ms,513,14),"conditional recovery rejects wildcard phase/wrong family/no Post/already Post/foreign weapon or zero duration");}
    setupConditional();Check(!Resolve(clip,ms,11,14),"different current model clip cannot use a matching conditional property family");
    VirtualFree(kernel::g_base,0,MEM_RELEASE);kernel::g_base=nullptr;
    std::printf("PASS: %u production Post clip checks; native model lookup ABI; no live process mutation\n",checks);
}
