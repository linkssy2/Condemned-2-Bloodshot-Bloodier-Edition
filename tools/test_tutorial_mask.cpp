#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include "game/tutorial_mask.h"
namespace kernel { uint8_t* g_base=nullptr; }
namespace logx { void Write(Level,const char*,...) {} }
namespace mem { bool IsCommitted(uint32_t p) { return p>=0x10000&&p<0x60000; } }
namespace {
constexpr uint32_t object=0x10000,view=0x11000,root=0x12000,table=0x12100,
    env=0x13000,strings=0x14000,node=0x15000,parent=0x16000,
    stack=0x20000,top=0x40000,scratch=0x3E000,get_env=0x82FFF000;
unsigned checks=0,pushed=0,popped=0,invoked=0,released=0;
bool success=true;
void Check(bool ok,const char* reason){++checks;if(!ok){std::fprintf(stderr,"FAIL: %s\n",reason);std::exit(1);}}
}
namespace kernel {
uint64_t CallGuest(PPCContext& ctx,uint32_t fn,const uint32_t* a,size_t n) {
    Check(ctx.r[1]==top-0x4000,"private native call stack");
    if(fn==0x82287AE0){Check(n==1&&a[0]==parent+100,"validated sprite this");return parent;}
    if(fn==get_env){Check(n==1&&a[0]==root,"root environment ABI");return env;}
    if(fn==0x822775E8){Check(n==2&&a[0]==strings+532&&std::string((char*)HostPtr(a[1]))=="__pc_response_mask","owned name interning");return node;}
    if(fn==0x82235500){
        Check(n==2&&a[0]==env&&std::bit_cast<double>(R64(a[1]))==100,"depth pushed first as native double");
        Check(pushed==popped,"first argument order");++pushed;W32(env+8,R32(env+8)+16);return 0;
    }
    if(fn==0x82233C50){
        Check(n==2&&a[0]==env+8&&R32(a[1])==node&&pushed==popped+1,"name pushed second as owned string handle");
        ++pushed;W32(env+8,R32(env+8)+16);W32(node,R32(node)+1);return 0;
    }
    if(fn==0x82257210){
        Check(n==1,"native create takes FnCall only");const uint32_t c=a[0];
        Check(R32(c)==0x8200C334&&R32(c+8)==parent+100&&R32(c+24)==env&&R32(c+28)==2&&R32(c+32)==1,"real FnCall this/environment/argument indexing");
        Check(R32(c+12)==0&&R64(c+16)==0&&R8(R32(c+4))==0,"unowned FunctionRef and initialized result");
        ++invoked;if(success){W8(R32(c+4),6);W32(R32(c+4)+4,0x17000);}return 0;
    }
    if(fn==0x82235340){Check(n==2&&a[0]==env+8&&a[1]==2&&pushed==popped+2,"both arguments popped even on create failure");popped+=2;W32(env+8,R32(env+8)-32);W32(node,R32(node)-1);return 0;}
    if(fn==0x8227BF48){Check(n==1&&R8(a[0])==6&&R32(a[0]+4)==0x17000,"internal clip result releases its retained handle");++released;return 0;}
    Check(false,"unexpected native call");return 0;
}
}
int main(){
    std::vector<uint8_t> memory(0x60000);kernel::g_base=memory.data();
    kernel::W32(object,0x8200B5A0);kernel::W32(object+4,view);kernel::W32(view+36,root);
    kernel::W32(root,table);kernel::W32(table+64,get_env);kernel::W32(env+132,strings);
    kernel::W32(env+8,stack-16);kernel::W32(env+12,stack);kernel::W32(env+32,1);kernel::W32(node,3);
    PPCContext context{};context.r[1]=top;condemned2::gfx::Movie movie(context,object);
    Check(condemned2::tutorial::CreateMask(movie,scratch,parent,"__pc_response_mask",100),"valid native creation succeeds");
    Check(pushed==popped&&released==1&&kernel::R32(node)==3&&kernel::R32(env+8)==stack-16,"all temporary ownership and operand stack restored");
    success=false;
    Check(!condemned2::tutorial::CreateMask(movie,scratch,parent,"__pc_response_mask",100),"undefined native result fails closed");
    Check(pushed==popped&&released==1&&kernel::R32(node)==3,"failure cleans native arguments without imaginary result ownership");
    const unsigned before=invoked;
    for(double depth:{-1.0,0.5,1048576.0})Check(!condemned2::tutorial::CreateMask(movie,scratch,parent,"__pc_response_mask",depth),"invalid depth rejected before mutation");
    Check(!condemned2::tutorial::CreateMask(movie,scratch,parent,std::string(64,'x'),100),"oversized name rejected");
    Check(invoked==before&&pushed==popped&&kernel::R32(node)==3,"argument rejection preserves ownership");
    std::ifstream image("evidence/updated-image.bin",std::ios::binary);Check(bool(image),"actual TU available");
    for(const auto& [address,word]:{std::pair{0x82257220u,0x83BE0004u},std::pair{0x82257248u,0x817E001Cu},
        std::pair{0x8225729Cu,0x39084000u},std::pair{0x82257384u,0x4BFFEF4Du},
        std::pair{0x8227CC98u,0x816A0018u},std::pair{0x8227CC9Cu,0x814A0020u},
        std::pair{0x8227C7D4u,0x39600006u},std::pair{0x8225E108u,0x93410080u}}){
        uint8_t b[4]{};image.seekg(8ull+address-0x82000000);image.read((char*)b,4);
        Check(bool(image)&&ppc_ld32(b)==word,"FnCall and retained-result ABI matches shipped TU instructions");
    }
    std::printf("PASS: %u native tutorial mask checks\n",checks);
}
