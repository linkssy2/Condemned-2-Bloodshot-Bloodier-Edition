#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "../src/game/text_language.cpp"

namespace {
uint8_t* memory;
std::vector<std::pair<uint32_t,uint32_t>> regions;
unsigned checks, loads, opens, closes, releases, refreshes, refresh_failures;
bool missing_file, parser_failure, invalid_text;
uint32_t visible_database, boot = app::kEnglish;
uint32_t source_database, loaded_database, requested_path;
constexpr uint32_t api=0x20000, english=0x21000, spanish=0x22000, engine=0x23000, files=0x24000, stream=0x25000;
constexpr uint32_t engine_table=0x26000, files_table=0x27000, stream_table=0x28000;
constexpr uint32_t french=0x29000, italian=0x2A000;
constexpr uint32_t get_files=0x82112000, open_file=0x82112004, close_file=0x82112008, out_string=0x30000;
void Check(bool v,const char* reason) { ++checks;if(!v){std::fprintf(stderr,"FAIL %u: %s\n",checks,reason);std::exit(1);} }
void Commit(uint32_t at,uint32_t size) {
#ifdef _WIN32
    Check(VirtualAlloc(memory+at,size,MEM_COMMIT,PAGE_READWRITE)!=nullptr,"commit isolated guest range");
#else
    Check(mprotect(memory+at,size,PROT_READ|PROT_WRITE)==0,"commit isolated guest range");
#endif
    regions.emplace_back(at,size);
}
void Reset() {
    for(auto [at,size]:regions)std::memset(memory+at,0,size);
    condemned2::cache={};condemned2::active_language=0;condemned2::refresh_pending=false;
    loads=opens=closes=releases=refreshes=refresh_failures=0;missing_file=parser_failure=invalid_text=false;
    boot=app::kEnglish;visible_database=english;
    source_database=english;loaded_database=spanish;requested_path=condemned2::paths[1];
    kernel::W32(0x11000,0x8200B5A0);kernel::W32(0x11004,0x12000);
    kernel::W32(condemned2::kApi,api);kernel::W32(api,condemned2::kApiTable);
    kernel::W32(condemned2::kApiTable+4,0x8281D950);kernel::W32(condemned2::kApiTable+8,0x8281CB08);
    kernel::W32(condemned2::kDatabase,english);kernel::W32(condemned2::kPath,condemned2::paths[0]);
    kernel::W32(english,api);kernel::W32(english+24,6000);kernel::W32(spanish,api);kernel::W32(spanish+24,6000);
    for (auto database : {french,italian}) { kernel::W32(database,api);kernel::W32(database+24,6000); }
    kernel::W32(condemned2::kFiles,engine);kernel::W32(engine,engine_table);kernel::W32(engine_table+36,get_files);
    kernel::W32(files,files_table);kernel::W32(files_table+8,open_file);kernel::W32(stream,stream_table);kernel::W32(stream_table,close_file);
    for(unsigned i=0;i<condemned2::paths.size();++i)std::strcpy(reinterpret_cast<char*>(memory+condemned2::paths[i]),condemned2::names[i]);
}
condemned2::gfx::Movie Movie() { PPCContext c{};c.r[1]=0x60000;return {c,0x11000}; }
}
namespace mem { bool IsCommitted(uint32_t at) { return std::any_of(regions.begin(),regions.end(),[&](auto r){return at>=r.first&&at-r.first<r.second;}); } }
namespace app { uint32_t BootLanguage(){return boot;} }
namespace kernel {
uint8_t* g_base;
uint64_t CallGuest(PPCContext&,uint32_t fn,const uint32_t* args,size_t count) {
    const std::vector<uint32_t> a(args,args+count);
    if(fn==get_files){Check(a==std::vector<uint32_t>{engine},"native filesystem receiver");return files;}
    if(fn==open_file){++opens;Check(a==std::vector<uint32_t>{files,requested_path},"open exact selected resource path");return missing_file?0:stream;}
    if(fn==close_file){++closes;Check(a==std::vector<uint32_t>{stream},"close native stream once");return 0;}
    if(fn==0x8281D950){++loads;Check(a==std::vector<uint32_t>{api,stream},"native parser ABI");Check(R32(condemned2::kDatabase)==source_database,"candidate load preserves active DB");return parser_failure?0:loaded_database;}
    if(fn==0x8281DA60){Check(a.size()==3&&a[0]==api&&a[1]==loaded_database,"candidate lookup ABI");const std::string key(reinterpret_cast<char*>(memory+a[2]));
        Check(key=="IDS_BACK"||key=="IDS_OPTIONS","known localized IDs checked");const char* text=invalid_text?"missing":key=="IDS_BACK"?"Volver":"Opciones";
        std::strcpy(reinterpret_cast<char*>(memory+out_string),text);return out_string;}
    if(fn==0x8281CB08){++releases;Check(a.size()==2&&a[0]==api&&(a[1]==english||a[1]==spanish||a[1]==french||a[1]==italian)&&a[1]!=R32(condemned2::kDatabase),"only retained/invalid candidate released");return 0;}
    Check(false,"unexpected guest call");return 0;
}
}
namespace condemned2 {
bool RefreshNativeLocalizedText(gfx::Movie&,std::string& error) {
    ++refreshes;visible_database=kernel::R32(kDatabase);
    if(refresh_failures){--refresh_failures;error="injected refresh failure";return false;}
    error.clear();return true;
}
}
PPC_EXTERN_FUNC(__imp__sub_826B3BF8) {
    Check(ctx.r[3]==0x82966DC0,"original owner release receiver preserved");
    const uint32_t count=kernel::R32(0x82966DC0);kernel::W32(0x82966DC0,count-1);
    if(count==1){kernel::W32(condemned2::kApi,0);kernel::W32(condemned2::kDatabase,0);}
}
PPC_EXTERN_FUNC(__imp__sub_826F9858) { Check(false,"supported languages do not need original selector fallback"); }
int main() {
#ifdef _WIN32
    memory=static_cast<uint8_t*>(VirtualAlloc(nullptr,size_t(1)<<32,MEM_RESERVE,PAGE_NOACCESS));Check(memory!=nullptr,"reserve sparse guest address space");
#else
    memory=static_cast<uint8_t*>(mmap(nullptr,size_t(1)<<32,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));Check(memory!=MAP_FAILED,"reserve sparse guest address space");
#endif
    kernel::g_base=memory;Commit(0x10000,0x60000);Commit(0x8206C000,0x1000);Commit(0x82087000,0x1000);
    Commit(0x82964000,0x3000);Commit(0x82112000,0x1000);Commit(0x8281C000,0x2000);
    using namespace condemned2;std::string error;Reset();auto movie=Movie();
    Check(ApplyNativeTextLanguage(movie,app::kEnglish,error)&&loads==0,"unchanged language needs no work");
    Check(!ApplyNativeTextLanguage(movie,app::kJapanese,error)&&opens==0,"unsupported language rejected");
    Check(ApplyNativeTextLanguage(movie,app::kSpanish,error),"Spanish applies without restart");
    Check(NativeTextLanguage()==app::kSpanish&&kernel::R32(kDatabase)==spanish&&kernel::R32(kPath)==paths[1],"active language and native handle/path commit together");
    Check(loads==1&&closes==1&&releases==0&&visible_database==spanish,"candidate verified, stream closed, old text retained");
    for(unsigned i=0;i<8;++i){Check(ApplyNativeTextLanguage(movie,app::kEnglish,error),"English table reused");Check(ApplyNativeTextLanguage(movie,app::kSpanish,error),"Spanish table reused");}
    Check(loads==1&&releases==0,"repeated toggles remain bounded to two databases");
    Reset();movie=Movie();boot=app::kSpanish;source_database=spanish;loaded_database=english;requested_path=paths[0];
    kernel::W32(kDatabase,spanish);kernel::W32(kPath,paths[1]);
    Check(ApplyNativeTextLanguage(movie,app::kEnglish,error)&&NativeTextLanguage()==app::kEnglish&&kernel::R32(kDatabase)==english,"Spanish boot can switch directly to English");
    Check(ApplyNativeTextLanguage(movie,app::kSpanish,error)&&loads==1,"Spanish startup database retained and reused");
    Reset();movie=Movie();kernel::W32(api,0);
    Check(!ApplyNativeTextLanguage(movie,app::kSpanish,error)&&opens==0,"unknown native API refused before I/O");
    Reset();movie=Movie();kernel::W8(paths[1],'X');
    Check(!ApplyNativeTextLanguage(movie,app::kSpanish,error)&&opens==0,"mismatched title resource path refused before I/O");
    Reset();movie=Movie();missing_file=true;
    Check(!ApplyNativeTextLanguage(movie,app::kSpanish,error)&&loads==0&&closes==0,"missing file keeps existing language");
    Check(kernel::R32(kDatabase)==english&&NativeTextLanguage()==app::kEnglish,"failure leaves active DB intact");
    Reset();movie=Movie();parser_failure=true;
    Check(!ApplyNativeTextLanguage(movie,app::kSpanish,error)&&closes==1&&releases==0,"parser failure still closes stream");
    Reset();movie=Movie();invalid_text=true;
    Check(!ApplyNativeTextLanguage(movie,app::kSpanish,error)&&releases==1,"invalid known-ID lookups reject and release candidate");
    Check(kernel::R32(kDatabase)==english&&NativeTextLanguage()==app::kEnglish,"invalid candidate never installed");
    Reset();movie=Movie();refresh_failures=1;
    Check(!ApplyNativeTextLanguage(movie,app::kSpanish,error)&&refreshes==2,"failed refresh triggers previous-language refresh");
    Check(kernel::R32(kDatabase)==english&&visible_database==english&&NativeTextLanguage()==app::kEnglish,"refresh rollback restores native DB and visible text");
    Check(ApplyNativeTextLanguage(movie,app::kSpanish,error)&&loads==1,"retry reuses verified candidate");
    Reset();movie=Movie();refresh_failures=2;
    Check(!ApplyNativeTextLanguage(movie,app::kSpanish,error)&&refresh_pending,"failed rollback remains recoverable");
    Check(ApplyNativeTextLanguage(movie,app::kEnglish,error)&&!refresh_pending&&refreshes==3,"same-language retry retries pending text refresh");
    Reset();movie=Movie();Check(ApplyNativeTextLanguage(movie,app::kSpanish,error),"prepare lifetime cleanup");
    Check(ApplyNativeTextLanguage(movie,app::kEnglish,error),"inactive Spanish retained for cleanup");
    PPCContext ctx{};ctx.r[3]=0x82966DC0;ctx.r[1]=0x60000;kernel::W32(0x82966DC0,2);
    sub_826B3BF8(ctx,memory);Check(releases==0&&cache.api==api,"intermediate owner release preserves both databases");
    sub_826B3BF8(ctx,memory);Check(releases==1&&cache.api==0&&active_language==app::kEnglish,"last owner release frees inactive DB and clears cache before original teardown");
    Reset();movie=Movie();Check(ApplyNativeTextLanguage(movie,app::kSpanish,error),"prepare Spanish owner teardown");
    kernel::W32(0x82966DC0,1);sub_826B3BF8(ctx,memory);
    Check(NativeTextLanguage()==app::kSpanish&&cache.api==0,"owner teardown preserves selected session language");
    sub_826F9858(ctx,memory);Check(ctx.r[3]==paths[1],"future native resource load selects Spanish after owner reinitialization");
    for (const auto language : {app::kFrench, app::kItalian}) {
        Reset(); movie=Movie(); requested_path=paths[Index(language)];
        Check(ApplyNativeTextLanguage(movie,language,error),"additional disc language applies without restart");
        Check(NativeTextLanguage()==language&&kernel::R32(kPath)==requested_path&&visible_database==spanish,
              "selected language updates native resource and visible text together");
        sub_826F9858(ctx,memory); Check(ctx.r[3]==requested_path,"resource reload keeps selected disc language");
        Check(ApplyNativeTextLanguage(movie,app::kEnglish,error),"return to cached English");
        Check(ApplyNativeTextLanguage(movie,language,error)&&loads==1,"selected language cache reused");
        Reset(); movie=Movie(); requested_path=paths[Index(language)]; missing_file=true;
        Check(!ApplyNativeTextLanguage(movie,language,error)&&NativeTextLanguage()==app::kEnglish,
              "missing additional language preserves English");
    }
    Reset();movie=Movie();
    const uint32_t databases[]{english,spanish,french,italian};
    for (unsigned i=1;i<languages.size();++i) {
        source_database=kernel::R32(kDatabase);loaded_database=databases[i];requested_path=paths[i];
        Check(ApplyNativeTextLanguage(movie,languages[i],error),"load four distinct language databases in one session");
    }
    for (auto language : languages) Check(ApplyNativeTextLanguage(movie,language,error),"reuse each retained language");
    Check(loads==3&&releases==0,"four-language cache stays bounded and keeps previous subtitle pointers alive");
    kernel::W32(0x82966DC0,1);ctx.r[3]=0x82966DC0;sub_826B3BF8(ctx,memory);
    Check(releases==3&&cache.api==0,"final teardown frees all three inactive languages");
    std::printf("PASS %u native text-language transaction checks\n",checks);
}
