// Native GPS texture/program gate and generated shader. No running game or input.
#define NOMINMAX
#include <windows.h>
#include <dxcapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <iterator>
#include "common/input.h"
#include "common/gps_prompt_shader.h"
#include "common/controller_prompt_art.h"
#include "gpu/compiler.h"
#include "../src/common/afterimage_shader.cpp"

namespace logx {void Write(Level,const char* f,...){va_list a;va_start(a,f);vfprintf(stderr,f,a);va_end(a);fputs("\n",stderr);}}
namespace app { std::filesystem::path ExeDir(){return std::filesystem::current_path()/"out/build/release";} }
// AO has its own render tests; this fixture verifies the production GPS hooks.
namespace condemned2 {
struct AmbientOcclusion::Impl {};
AmbientOcclusion::AmbientOcclusion(int (*)()) {}
AmbientOcclusion::~AmbientOcclusion()=default;
void AmbientOcclusion::Reset(gpu::Context&) {}
void AmbientOcclusion::Present(gpu::Context&) {}
void AmbientOcclusion::Resolve(gpu::Context&,const gpu::State&,gpu::Target&,const gpu::ResolveArgs&) {}
void AmbientOcclusion::ResetScene() {}
void AmbientOcclusion::ResolveScene(gpu::SceneContext&,const gpu::State&,gpu::Target&,gpu::Target*,const gpu::ResolveArgs&) {}
}
namespace {
unsigned checks=0,snapshot_reads=0;
condemned2::GpsPromptSnapshot snapshot;
void Check(bool okay,const char* message){++checks;if(!okay){fprintf(stderr,"FAIL %u: %s\n",checks,message);exit(1);}}
std::vector<uint8_t> Read(const char* path){std::ifstream f(path,std::ios::binary);Check(bool(f),path);return {std::istreambuf_iterator<char>(f),{}};}
uint32_t BeGps(const uint8_t* p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
uint64_t Fnv(const std::vector<uint8_t>& b){uint64_t h=14695981039346656037ull;for(auto v:b)h=(h^v)*1099511628211ull;return h;}
void Compile(const std::string& source,const char* stem){
 using Microsoft::WRL::ComPtr;
 const auto path=std::string("evidence/windows-native-tool-motion-123/gps/")+stem;
 std::ofstream(path+".hlsl")<<source;
 static HMODULE library=LoadLibraryW(L"out/build/release/dxcompiler.dll");
 auto create=library?reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(library,"DxcCreateInstance")):nullptr;
 Check(create,"existing DXC loaded");ComPtr<IDxcCompiler3> compiler;Check(SUCCEEDED(create(CLSID_DxcCompiler,IID_PPV_ARGS(&compiler))),"create DXC");
 DxcBuffer input{source.data(),source.size(),DXC_CP_UTF8};
 const wchar_t* args[]={L"-E",L"main",L"-T",L"ps_6_0",L"-HV",L"2021",L"-O3",L"-Gis",L"-Qstrip_debug",L"-Qstrip_reflect"};
 ComPtr<IDxcResult> result;Check(SUCCEEDED(compiler->Compile(&input,args,UINT(std::size(args)),nullptr,IID_PPV_ARGS(&result))),"DXC request");
 HRESULT status=E_FAIL;result->GetStatus(&status);ComPtr<IDxcBlobUtf8> errors;result->GetOutput(DXC_OUT_ERRORS,IID_PPV_ARGS(&errors),nullptr);
 if(errors&&errors->GetStringLength()){fprintf(stderr,"%s",errors->GetStringPointer());std::ofstream(path+".diagnostics.txt")<<errors->GetStringPointer();}
 Check(SUCCEEDED(status),"translated GPS shader compiles with DXC");ComPtr<IDxcBlob> blob;
 Check(SUCCEEDED(result->GetOutput(DXC_OUT_OBJECT,IID_PPV_ARGS(&blob),nullptr)),"DXC bytecode result");
 std::ofstream(path+".dxil",std::ios::binary).write(static_cast<const char*>(blob->GetBufferPointer()),blob->GetBufferSize());
 printf("DXC %s: %zu source bytes, %zu bytecode bytes\n",stem,source.size(),blob->GetBufferSize());
}
}
namespace condemned2 {
GpsPromptSnapshot GetGpsPromptSnapshot(){++snapshot_reads;return snapshot;}
}

int main(){
 float no_input[4]={-1,-1,-1,-1};condemned2::FillGpsPromptConstants(no_input);
 Check(std::all_of(std::begin(no_input),std::end(no_input),[](float v){return v==0;}),"shader preparation without live input provider retains native controller artwork");
 condemned2::SetGpsPromptSnapshotReader(condemned2::GetGpsPromptSnapshot);
 const auto native=Read("evidence/windows-native-tool-motion-123/gps/live-14A51000.tex");
 Check(native.size()==52+65536,"captured native texture envelope");
 uint32_t words[6];for(unsigned i=0;i<6;++i)words[i]=BeGps(native.data()+28+4*i);
 auto fetch=xenos::DecodeTextureFetch(words);
 Check(fetch.width==256&&fetch.height==512&&fetch.format==xenos::TexFormat::k_DXT1,"captured exact BC1 shape");
 auto levels=xenos::Levels(fetch);Check(!levels.empty()&&levels[0].address==0,"capture base is normalized without changing texture layout");
 std::vector<uint8_t> host;uint32_t pitch=0;xenos::LoadLevel(native.data()+52,fetch,levels[0],0,host,pitch);
 Check(host.size()==65536&&pitch==512,"production decoder yields exact host BC1 byte count and pitch");
 Check(Fnv(host)==0x6BD47BF34FAC9911ull,"production LoadLevel independently confirms exact texture fingerprint");
 Check(host==Read("evidence/windows-native-tool-motion-123/gps/normalized-bc1.bin"),"independent normalization matches production upload bytes");
 std::ofstream("evidence/windows-native-tool-motion-123/gps/test-loaded-bc1.bin",std::ios::binary).write(reinterpret_cast<const char*>(host.data()),host.size());
 fetch.base=0x14A51000;
 uint8_t marker=0;condemned2::DecodeGpsPromptTexture(fetch,0,0,host,pitch,marker);
 Check(marker!=0,"only exact captured side-screen receives GPS texture marker");
 Check(condemned2::GpsPromptTexture(fetch),"native texture metadata accepted");
 for(unsigned i=0;i<host.size();i+=257){auto changed=host;changed[i]^=1;uint8_t flag=0;condemned2::DecodeGpsPromptTexture(fetch,0,0,changed,pitch,flag);Check(flag==0,"changed native BC1 content never matches GPS fingerprint");}
 for(unsigned failure=0;failure<10;++failure){
  auto f=fetch;auto bytes=host;uint32_t row_pitch=pitch,face=0,level=0;
  if(failure==0)f.width=255;if(failure==1)f.height=511;if(failure==2)f.format=xenos::TexFormat::k_8_8_8_8;
  if(failure==3)f.dimension=xenos::Dimension::Cube;if(failure==4)row_pitch=511;
  if(failure==5)face=1;if(failure==6)level=1;if(failure==7)bytes.pop_back();if(failure==8)f.base=0;if(failure==9)f.depth=2;
  uint8_t flag=0;condemned2::DecodeGpsPromptTexture(f,face,level,bytes,row_pitch,flag);Check(flag==0,"different texture metadata, subresource, or storage stays native");
 }
 auto relocated=fetch;relocated.base=0x1000;uint8_t independent_flag=0x80;
 condemned2::DecodeGpsPromptTexture(relocated,0,0,host,pitch,independent_flag);
 Check(independent_flag==(0x80|marker),"content match survives guest relocation and preserves unrelated texture flags");
 auto invalid_bytes=host;invalid_bytes[0]^=1;condemned2::DecodeGpsPromptTexture(fetch,0,0,invalid_bytes,pitch,independent_flag);
 Check(independent_flag==0x80,"failed content revalidation clears only GPS identity");
 auto bytes=Read("evidence/windows-native-tool-motion-123/gps/native-program.bin");
 Check(bytes.size()==60&&Fnv(bytes)==0xEC6BD4A57C8038E0ull,"captured HLSL is linked to exact original fifteen-word native program");
 std::vector<uint32_t> code(bytes.size()/4);for(unsigned i=0;i<code.size();++i)code[i]=BeGps(bytes.data()+4*i);
 Check(condemned2::GpsPromptProgram(code.data(),code.size()),"exact native GPS program accepted");
 Check(!condemned2::GpsPromptProgram(nullptr,code.size())&&!condemned2::GpsPromptProgram(code.data(),code.size()-1),"missing and truncated native programs rejected");
 for(unsigned i=0;i<code.size();++i){code[i]^=1;Check(!condemned2::GpsPromptProgram(code.data(),code.size()),"every altered native program word is rejected");code[i]^=1;}
 gpu::ShaderInfo info;gpu::g_shader_hooks=nullptr;
 const auto original=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info);
 std::ofstream("evidence/renderer-switching/gps-unmodified.hlsl")<<original;
 Check(!info.unknown&&info.textures.size()==1&&info.textures[0].fetch==0&&info.exports==1,"original GPS translator contract");
 const auto captured=Read("evidence/windows-native-tool-motion-123/gps/native-program.hlsl");
 std::string captured_text(captured.begin(),captured.end());captured_text.erase(std::remove(captured_text.begin(),captured_text.end(),'\r'),captured_text.end());
 // The capture predates shared pixel-center correction. Account for exactly
 // those additions; retain the full native instruction comparison below.
 const auto base_at=captured_text.find("    int g_base_vertex;\n");Check(base_at!=std::string::npos,"captured Draw layout");
 captured_text.insert(base_at+std::string("    int g_base_vertex;\n").size(),"    float g_input_shift;\n");
 const auto run_at=captured_text.find("    Run();\n");Check(run_at!=std::string::npos,"captured pixel entry point");
 captured_text.insert(run_at,"    if (g_input_shift != 0) {\n        [unroll] for (uint k = 0; k < 16; k++) r[k] -= (ddx_fine(i.v[k]) + ddy_fine(i.v[k])) * g_input_shift;\n    }\n");
 Check(original==captured_text,"unmodified GPS translation equals independently matched captured HLSL");
 Afterimage extension{nullptr};gpu::g_shader_hooks=extension.Shaders();
 Check(gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),{},info)==original,"new extension leaves unflagged original GPS HLSL byte-identical");
 Check(extension.Fetched(0,0).empty()&&extension.Fetched(0,0x80).empty(),"unrelated texture flags add no fetch override");
 gpu::ShaderOptions declarations_options;declarations_options.tex_flags[0]=marker;
 Check(extension.Declarations(gpu::ShaderStage::Vertex,declarations_options).empty()&&
       extension.Declarations(gpu::ShaderStage::Pixel,{}).empty(),"GPS declarations never alter vertex or unflagged shaders");
 gpu::State state;std::array<uint8_t,32*24> fetch_data{};std::copy(native.begin()+28,native.begin()+52,fetch_data.begin());
 const uint32_t runtime_address=__builtin_bswap32(words[1]|fetch.base);std::memcpy(fetch_data.data()+4,&runtime_address,4);state.fetch=fetch_data.data();
 extension.BeginDraw(state,code.data(),code.size(),&info);
 Check(extension.ChangesTextures(),"only recognized GPS draw requests texture callbacks");
 uint8_t sampled=0;extension.Sampled(fetch,false,marker,sampled);Check(sampled==marker,"matching native program and exact decoded texture enable replacement");
 sampled=0;extension.Sampled(fetch,true,marker,sampled);Check(!sampled,"resolved render targets cannot impersonate authored GPS texture");
 sampled=0;extension.Sampled(fetch,false,0,sampled);Check(!sampled,"unidentified matching-size texture remains original");
 auto other_fetch=fetch;other_fetch.width=512;sampled=0;extension.Sampled(other_fetch,false,marker,sampled);Check(!sampled,"metadata mismatch cannot reuse GPS marker");
 for(unsigned failure=0;failure<6;++failure){
  auto candidate=info;auto changed=code;auto current=state;
  if(failure==0)candidate.exports=2;if(failure==1)candidate.writes_depth=true;
  if(failure==2)candidate.textures.clear();if(failure==3)candidate.textures.push_back(candidate.textures.front());
  if(failure==4)changed[0]^=1;if(failure==5)current.fetch=nullptr;
  extension.BeginDraw(current,changed.data(),changed.size(),&candidate);
  Check(!extension.ChangesTextures(),"unrelated pixel contract or missing fetch cannot activate GPS routing");
  uint8_t flag=0;extension.Sampled(fetch,false,marker,flag);Check(!flag,"decoded GPS texture alone never bypasses exact program contract");
  gpu::ShaderOptions portable;float constants[4]{};
  extension.PortableDraw(current,changed.data(),changed.size(),candidate,[&](auto,auto){return marker;},portable,constants);
  Check(!portable.tex_flags[0],"portable renderer retains exact GPS program and texture contract");
 }
 gpu::ShaderOptions portable;float portable_constants[4]{};
 extension.PortableDraw(state,code.data(),code.size(),info,[](auto,auto){return uint8_t(0);},portable,portable_constants);
 Check(!portable.tex_flags[0],"portable renderer refuses unrecognized texture contents");
 extension.PortableDraw(state,code.data(),code.size(),info,[&](auto,auto){return marker;},portable,portable_constants);
 Check(portable.tex_flags[0]==marker,"portable renderer enables identified GPS artwork without D3D12 context");
 extension.BeginDraw(state,code.data(),code.size(),&info);
 snapshot.keys={{'W','S','A','D','I','K','E','G',VK_SHIFT}};
 for(const auto& keys:std::array<std::array<uint32_t,9>,4>{{snapshot.keys,{{'4','5','6','7','8','9','T','Y','U'}},{{VK_F4,VK_F6,VK_F7,VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_SPACE,VK_CONTROL,VK_MENU}},{{0,0,0,0,0,0,0,0,0}}}}){
  snapshot.keys=keys;snapshot.device=condemned2::PromptDevice::KeyboardMouse;
  float ext[4]={-1,-1,-1,-1};const auto reads=snapshot_reads;extension.Constants(nullptr,ext,nullptr,1);
  Check(snapshot_reads==reads+1,"one immutable input snapshot supplies all nine keycaps for a draw");
  Check(ext[3]==1,"keyboard device enables in-texture keyboard prompts");
  for(unsigned i=0;i<9;++i)Check(((uint32_t(ext[i/3])>>(8*(i%3)))&255)==keys[i],"all nine actual bound keys reach shader constants in native control order");
  for(unsigned i=0;i<3;++i)Check(std::isfinite(ext[i])&&ext[i]>=0&&ext[i]<=16777215&&float(uint32_t(ext[i]))==ext[i],"packed keys are exactly representable finite 24-bit floats");
 }
 snapshot.device=condemned2::PromptDevice::Controller;float ext[4]={};
 for(auto family:{input::PadFamily::Xbox,input::PadFamily::PlayStation,input::PadFamily::Nintendo,static_cast<input::PadFamily>(255)}) {
  snapshot.family=family;extension.Constants(nullptr,ext,nullptr,1);
  const float expected=family==input::PadFamily::PlayStation?2.f:family==input::PadFamily::Nintendo?3.f:0.f;
  Check(ext[3]==expected,"active controller family selects bitmap legend while Xbox/unknown preserve native artwork");
  snapshot.device=condemned2::PromptDevice::KeyboardMouse;extension.Constants(nullptr,ext,nullptr,1);
  Check(ext[3]==1,"keyboard activity overrides connected controller family");snapshot.device=condemned2::PromptDevice::Controller;
 }
 for(auto family:{input::PadFamily::PlayStation,input::PadFamily::Nintendo})
  for(auto button:{condemned2::ControllerPromptButton::StickLeft,condemned2::ControllerPromptButton::StickRight,
      condemned2::ControllerPromptButton::A,condemned2::ControllerPromptButton::RightShoulder,condemned2::ControllerPromptButton::LeftShoulder}) {
   const auto token=condemned2::ControllerPromptToken(family,button);
   Check(token,"each GPS action has a concrete family-specific bitmap token");
   const auto art=condemned2::ControllerPromptPixels(token);
   Check(art.rgba&&art.width&&art.height,"each GPS controller bitmap has actual source pixels");
   unsigned visible=0,transparent=0;for(unsigned p=0;p<unsigned(art.width)*art.height;++p){visible+=art.rgba[p*4+3]>0;transparent+=art.rgba[p*4+3]<255;}
   Check(visible&&transparent,"controller bitmap preserves both drawn icon and transparent silhouette");
  }
 const auto declarations=condemned2::GpsPromptDeclarations();
 const std::string pixels_name="static const uint4 c2GpsControllerPixels[";const auto packed_begin=declarations.find(pixels_name);
 Check(packed_begin!=std::string::npos,"controller art is embedded as bitmap pixels in immutable shader declarations");
 const auto packed_count=std::stoul(declarations.substr(packed_begin+pixels_name.size()));
 Check(packed_count>0&&packed_count<=1280,"ten controller bitmaps use no more than 20 KiB packed color data");
 condemned2::SetGpsPromptSnapshotReader(nullptr);condemned2::FillGpsPromptConstants(ext);
 Check(ext[3]==0,"shader preparation without a runtime provider always preserves native Xbox art");
 condemned2::SetGpsPromptSnapshotReader(condemned2::GetGpsPromptSnapshot);
 gpu::ShaderOptions opt;opt.tex_flags[0]=marker;
 const auto replaced=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),opt,info);
 Check(replaced!=original&&!info.unknown,"flagged GPS source includes supported replacement without changing native instruction coverage");
 Compile(original,"test-original-gps");Compile(replaced,"test-keycap-gps");
 for(auto target:{gpu::ShaderTarget::Dxbc,gpu::ShaderTarget::Spirv}) {
  auto source=gpu::TranslateShader(gpu::ShaderStage::Pixel,code.data(),code.size(),opt,info,target);
  std::vector<uint8_t> compiled;
  Check(gpu::CompileHlsl(source,target==gpu::ShaderTarget::Dxbc?L"ps_5_0":L"ps_6_0",compiled,target)&&!compiled.empty(),"controller and keyboard GPS art compiles for native alternate API");
 }
 extension.EndDraw();extension.BeginDraw(state,nullptr,0,nullptr);Check(!extension.ChangesTextures(),"next unrelated draw disables GPS texture routing");
 sampled=0;extension.Sampled(fetch,false,marker,sampled);Check(!sampled,"decoded GPS artwork is unmodified under every other program");
 const auto reads=snapshot_reads;extension.Constants(nullptr,ext,nullptr,1);Check(snapshot_reads==reads,"unrelated draws never query input bindings");
 gpu::g_shader_hooks=nullptr;
 printf("PASS %u GPS native texture/program, binding snapshot, fallback and DXC checks\n",checks);
}
