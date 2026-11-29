// Production refresh against an isolated, bounded native display-tree fixture.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "../src/game/text_language_refresh.cpp"

namespace {
uint8_t* memory;
std::vector<std::pair<uint32_t,uint32_t>> regions;
std::vector<uint32_t> rebuilt;
unsigned checks;
uint32_t unavailable_page;
constexpr uint32_t wrapper=0x10000,view=0x11000,root=0x12000,nested=0x14000;
constexpr uint32_t a=0x20000,b=0x22000,c=0x24000,literal=0x26000,no_translate=0x28000;
constexpr uint32_t format=0x60000,font=0x61000,english=0x62000,spanish=0x63000;
void Check(bool condition,const char* reason) { ++checks;if(!condition){std::fprintf(stderr,"FAIL %u: %s\n",checks,reason);std::exit(1);} }
void Commit(uint32_t at,uint32_t size) {
#ifdef _WIN32
    Check(VirtualAlloc(memory+at,size,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated guest memory");
#else
    Check(mprotect(memory+at,size,PROT_READ|PROT_WRITE)==0,"commit isolated guest memory");
#endif
    regions.emplace_back(at,size);
}
void Sprite(uint32_t at,std::initializer_list<uint32_t> children) {
    kernel::W32(at,condemned2::kSprite);kernel::W32(at+156,at+0xB0);kernel::W32(at+160,uint32_t(children.size()));
    unsigned i=0;for(uint32_t child:children)kernel::W32(at+0xB0+(i++)*8+4,child);
}
void Field(uint32_t at,const char* text,int tag=1) {
    kernel::W32(at,condemned2::kTextField);kernel::W32(at+0x90,format);
    kernel::W8(at+0x104,uint8_t(tag));
    if(tag>=0)std::strcpy(reinterpret_cast<char*>(memory+at+0x105),text);
    else {const uint32_t data=at+0x400;kernel::W32(at+0x104+(tag==-1?12:4),data);std::strcpy(reinterpret_cast<char*>(memory+data),text);}
}
void Reset() {
    for(auto [at,size]:regions)std::memset(memory+at,0,size);
    rebuilt.clear();unavailable_page=0;condemned2::refreshed_movies.clear();condemned2::text_refresh_started=false;
    kernel::W32(wrapper,0x8200B5A0);kernel::W32(wrapper+4,view);kernel::W32(view+36,root);
    kernel::W32(condemned2::kDatabaseHandle,english);
    Sprite(root,{a,nested,literal,no_translate});Sprite(nested,{b,c});
    Field(a,"#IDS_A");Field(b,"#IDS_LONG_NAME",-1);Field(c,"#IDS_OPTIONS",-2);
    Field(literal,"123");Field(no_translate,"#NO_TRANSLATE");kernel::W8(no_translate+0x150,1);
    kernel::W32(format+0x48,font);
}
condemned2::gfx::Movie Movie(uint32_t object=wrapper) { PPCContext ctx{};ctx.r[1]=0x90000;return {ctx,object}; }
}
namespace mem {
bool IsCommitted(uint32_t at) {
    if(unavailable_page && (at&~4095u)==unavailable_page)return false;
    return std::any_of(regions.begin(),regions.end(),[&](auto region){return at>=region.first&&at-region.first<region.second;});
}
}
namespace kernel {
uint8_t* g_base;
uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* args,size_t count) {
    Check(fn==condemned2::kRebuildText&&count==1,"only native layout rebuild is dispatched, no timeline or AS events");
    Check(ctx.r[1]==0x8C000,"native call uses isolated scratch stack");
    const uint32_t field=args[0];Check(R32(field)==condemned2::kTextField,"native rebuild receiver is an exact TextField");
    rebuilt.push_back(field);W32(field+0x180,R32(condemned2::kDatabaseHandle));return 0;
}
}
int main(int argc,char** argv) {
#ifdef _WIN32
    memory=static_cast<uint8_t*>(VirtualAlloc(nullptr,size_t(1)<<32,MEM_RESERVE,PAGE_NOACCESS));Check(memory!=nullptr,"reserve guest address space");
#else
    memory=static_cast<uint8_t*>(mmap(nullptr,size_t(1)<<32,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));Check(memory!=MAP_FAILED,"reserve guest address space");
#endif
    kernel::g_base=memory;Commit(0x10000,0x80000);Commit(0x82966000,0x1000);Commit(0x82270000,0x1000);
    using namespace condemned2;std::string error;Reset();auto movie=Movie();
    RefreshNativeTextOnDisplay(movie);Check(rebuilt.empty(),"normal startup performs no additional text rebuild");
    Check(RefreshNativeLocalizedText(movie,error)&&error.empty(),"live original-token fields refresh successfully");
    std::sort(rebuilt.begin(),rebuilt.end());Check(rebuilt==std::vector<uint32_t>{a,b,c},"inline, owned and borrowed source strings including hidden child refresh; literals/noTranslate stay untouched");
    Check(std::strcmp(reinterpret_cast<char*>(memory+a+0x105),"#IDS_A")==0,"original authored token survives refresh");
    const size_t once=rebuilt.size();RefreshNativeTextOnDisplay(movie);Check(rebuilt.size()==once,"unchanged movie and DB need no repeat layout work");
    kernel::W32(kDatabaseHandle,spanish);RefreshNativeTextOnDisplay(movie);
    Check(rebuilt.size()==once*2&&kernel::R32(a+0x180)==spanish,"changed DB refreshes before next display");
    Check(RefreshNativeLocalizedText(movie,error),"explicit transaction refresh invalidates cached movie state");
    kernel::W32(kDatabaseHandle,english);Check(RefreshNativeLocalizedText(movie,error)&&kernel::R32(b+0x180)==english,"rollback rebuild uses restored current database");
    Reset();movie=Movie();kernel::W8(a+0x150,2);
    Check(RefreshNativeLocalizedText(movie,error)&&std::find(rebuilt.begin(),rebuilt.end(),a)!=rebuilt.end(),"only exact native noTranslate value1 suppresses translation");
    Reset();movie=Movie();kernel::W32(format+0x48,0);
    Check(RefreshNativeLocalizedText(movie,error),"native missing-font early return remains valid");
    Reset();movie=Movie();kernel::W32(nested+0xB0+4,root);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty()&&!error.empty(),"cycle rejected before any field changes");
    Reset();movie=Movie();kernel::W32(nested+0xB0+4,a);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"duplicate live child rejected before mutation");
    Reset();movie=Movie();kernel::W32(root+160,8193);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"oversized display list rejected");
    Reset();movie=Movie();kernel::W32(root+156,0xFFFFfff8);kernel::W32(root+160,2);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"display-list arithmetic overflow rejected");
    Reset();movie=Movie();kernel::W32(root+156,0x6FFFC);kernel::W32(root+160,1);unavailable_page=0x70000;
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"array crossing an uncommitted page rejected");
    Reset();movie=Movie();kernel::W32(a+0x90,0xFFFFfff0);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"invalid format pointer rejected before native dereference");
    Reset();movie=Movie();kernel::W32(format+0x48,0xFFFFfff0);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"invalid font pointer rejected before native dereference");
    Reset();movie=Movie();kernel::W8(a+0x104,0xFD);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"unknown source string representation rejected");
    Reset();movie=Movie();std::memset(memory+a+0x105,'X',15);kernel::W8(a+0x105,'#');
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"unterminated inline key rejected without reading following fields");
    Reset();movie=Movie();kernel::W32(b+0x110,0xFFFFfff0);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"unreadable owned key rejected");
    Reset();movie=Movie();std::memset(memory+b+0x400,'X',4096);kernel::W8(b+0x400,'#');
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"unterminated long key rejected");
    Reset();movie=Movie();unavailable_page=0x88000;
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"insufficient native layout stack refused before mutation");
    unavailable_page=0;Check(RefreshNativeLocalizedText(movie,error),"failed refresh can retry after stack becomes available");
    Reset();movie=Movie();kernel::W32(kDatabaseHandle,0);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"no active DB does not cache a successful refresh");
    kernel::W32(kDatabaseHandle,english);RefreshNativeTextOnDisplay(movie);Check(rebuilt.size()==3,"later display retries after DB becomes available");
    Reset();movie=Movie();kernel::W32(root,0x12345678);
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"unknown root ABI refused");
    Reset();movie=Movie();Sprite(root,{0});
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"null live entry refused like native depth lookup invariant");
    Reset();movie=Movie();Sprite(root,{0x30000});
    for(unsigned i=0;i<130;++i)Sprite(0x30000+i*0x200,{0x30200+i*0x200});
    Check(!RefreshNativeLocalizedText(movie,error)&&rebuilt.empty(),"pathological display-tree depth bounded");
    Reset();movie=Movie();kernel::W32(literal,0x8200FF08);kernel::W32(literal+156,0xFFFFfff0);
    Check(RefreshNativeLocalizedText(movie,error)&&rebuilt.size()==3,"non-container artwork is never treated as a child list");
    // Another loaded movie can stay hidden through a switch and rollback.
    Reset();movie=Movie();constexpr uint32_t other=0x15000,other_view=0x16000,other_root=0x17000;
    kernel::W32(other,0x8200B5A0);kernel::W32(other+4,other_view);kernel::W32(other_view+36,other_root);Sprite(other_root,{c});auto hidden=Movie(other);
    Check(RefreshNativeLocalizedText(movie,error),"start language refresh session");rebuilt.clear();
    RefreshNativeTextOnDisplay(hidden);Check(rebuilt.size()==1,"second movie initially tracked after explicit refresh");
    kernel::W32(kDatabaseHandle,spanish);Check(RefreshNativeLocalizedText(movie,error),"current movie commits new language");
    const auto before_hidden=rebuilt.size();RefreshNativeTextOnDisplay(hidden);
    Check(rebuilt.size()==before_hidden+1&&kernel::R32(c+0x180)==spanish,"hidden loaded movie refreshes when displayed");
    kernel::W32(kDatabaseHandle,english);Check(RefreshNativeLocalizedText(movie,error),"restore prior language transaction");
    const auto before_rollback=rebuilt.size();RefreshNativeTextOnDisplay(hidden);
    Check(rebuilt.size()==before_rollback+1&&kernel::R32(c+0x180)==english,"hidden cache also invalidated on rollback");
    Sprite(0x19000,{b});kernel::W32(other_view+36,0x19000);const auto before_reuse=rebuilt.size();RefreshNativeTextOnDisplay(hidden);
    Check(rebuilt.size()==before_reuse+1,"reused wrapper with replacement root refreshes");
    if(argc==2) {
        std::ifstream image(argv[1],std::ios::binary);Check(bool(image),"open exact native TU image");
        for(auto [address,word]:{std::pair{0x822599D4u,0x917F0000u},std::pair{0x82272584u,0x917F0000u},
            std::pair{0x82250ACCu,0x817F009Cu},std::pair{0x82250AD8u,0x806B0004u},std::pair{0x8229F340u,0x81630008u},
            std::pair{0x82270E18u,0x9421F6A0u},std::pair{0x82270E2Cu,0x817E0090u},std::pair{0x82270E30u,0x814B0048u},
            std::pair{0x82270F4Cu,0x897E0150u},std::pair{0x82270F50u,0x2B0B0001u},std::pair{0x82270F8Cu,0x3A5E0104u},
            std::pair{0x82270FD0u,0x38A00800u},std::pair{0x82270FDCu,0x816B0004u},std::pair{0x82271C1Cu,0x4BFFF1EDu}}) {
            uint8_t bytes[4]{};image.seekg(8ull+address-0x82000000);image.read(reinterpret_cast<char*>(bytes),4);
            Check(bool(image)&&ppc_ld32(bytes)==word,"exact native display-tree/source/rebuild ABI instruction");
        }
    }
#ifdef _WIN32
    VirtualFree(memory,0,MEM_RELEASE);
#else
    munmap(memory,size_t(1)<<32);
#endif
    std::printf("PASS %u native text refresh checks\n",checks);
}
