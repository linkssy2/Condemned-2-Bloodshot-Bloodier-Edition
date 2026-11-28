#include "dumpster_surface_capture.h"
namespace fixture {
constexpr uint32_t bsp=0x21000,poly_table=0x200000,poly_data=0x300000,normals=0x310000,poly_vertices=0x320000;
void DumpsterSetup() {
    Setup();Commit(0x82928000,4096);Commit(poly_table,94267*4);Commit(poly_data,44*256);Commit(normals,4096);Commit(poly_vertices,44*64);
    kernel::W32(0x82928158,bsp);kernel::W32(0x8292815C,423);kernel::W16(bsp,0);kernel::W16(bsp+2,1);
    kernel::W32(bsp+8,94267);kernel::W32(bsp+12,poly_table);
    unsigned slot=0;
    for(const auto& p:dumpster_capture::polygons) {
        const uint32_t poly=poly_data+slot*256,n=normals+slot*12,vertices=poly_vertices+slot*64;
        kernel::W32(poly_table+p.index*4,poly);
        for(unsigned i=0;i<7;++i)kernel::W32(poly+i*4,p.header[i]);
        kernel::W32(poly+28,n);for(unsigned i=0;i<3;++i)kernel::W32(n+i*4,p.normal[i]);
        for(unsigned i=0;i<p.count;++i){kernel::W32(poly+32+i*4,vertices+i*12);for(unsigned j=0;j<3;++j)kernel::W32(vertices+i*12+j*4,p.vertices[i*3+j]);}
        ++slot;
    }
    kernel::W32(model+8,49);kernel::W32(model+32+48*4,material);kernel::W32(value,20);
    kernel::W32(mesh+12,120);kernel::W32(mesh+24,(464+238)*6);
    for(unsigned i=0;i<2;++i){const uint32_t s=sections+(118+i)*24;
        kernel::W16(entries+i*48+36,118+i);kernel::W32(s,i?464*3:0);kernel::W32(s+4,0);
        kernel::W32(s+8,i?238:464);kernel::W16(s+16,48);kernel::W8(s+18,0);
    }
    unsigned vertex=0;
    for(const auto& w:dumpster_capture::witnesses){
        const uint32_t first=(w.section==118?0:464*3)+w.triangle*3;
        for(unsigned i=0;i<3;++i){kernel::W16(index_data+(first+i)*2,uint16_t(vertex));for(unsigned j=0;j<3;++j)kernel::W32(vertex_data+vertex*36+j*4,w.vertices[i*3+j]);++vertex;}
    }
    kernel::W32(mesh+28,vertex*36);
}
bool Dumpster(uint32_t polygon,uint32_t& surface) {
#ifdef DUMPSTER_MATERIAL_BEFORE
    return false;
#else
    return ResolveDumpsterSurface(world,bsp,polygon,surface);
#endif
}
void RejectDumpster(const char* why){uint32_t surface=0xCAFE;Check(!Dumpster(0x1E89,surface),why);Check(surface==0xCAFE,"rejected material correction leaves output untouched");}
void DumpsterTests() {
    DumpsterSetup();uint32_t surface=0;
    Check(Dumpster(0x1E89,surface)&&surface==20,"captured recessed front brush resolves authored Metal material");
    for(const auto& p:dumpster_capture::polygons){surface=0;Check(Dumpster(p.index,surface)&&surface==20,"all44 captured dumpster brush faces use matching visible material");}
    // Native capture geometry is the fixture, including non-axis-aligned planes
    // and the recessed front panel. It is not regenerated from production hashes.
    const uint32_t front=kernel::R32(poly_table+0x1E89*4);
    for(unsigned field=0;field<7;++field){DumpsterSetup();kernel::W32(front+field*4,kernel::R32(front+field*4)^1);RejectDumpster("altered collision header/ID/surface/plane fingerprint rejected");}
    for(unsigned field=0;field<3;++field){DumpsterSetup();const uint32_t n=kernel::R32(front+28);kernel::W32(n+field*4,kernel::R32(n+field*4)^1);RejectDumpster("altered collision normal rejected");}
    for(unsigned field=0;field<12;++field){DumpsterSetup();const uint32_t v=kernel::R32(front+32+(field/3)*4)+(field%3)*4;kernel::W32(v,kernel::R32(v)^1);RejectDumpster("altered collision vertex rejected");}
    DumpsterSetup();kernel::W32(front+32,0xFFFFFFFC);RejectDumpster("overflowing native vertex pointer rejected");
    DumpsterSetup();kernel::W32(front+28,0);RejectDumpster("missing native plane rejected");
    DumpsterSetup();kernel::W32(0x82928158,bsp+40);RejectDumpster("different active world resource rejected");
    DumpsterSetup();kernel::W32(bsp+8,94268);RejectDumpster("different world geometry count rejected");
    DumpsterSetup();kernel::W16(bsp,1);RejectDumpster("nonmain world index rejected");
    DumpsterSetup();kernel::W16(bsp+2,0);RejectDumpster("nonmain world flags rejected");
    DumpsterSetup();kernel::W32(0x8292787C,world+4);RejectDumpster("different active world owner rejected");
    DumpsterSetup();surface=0xCAFE;Check(!Dumpster(0x1E88,surface)&&surface==0xCAFE,"adjacent ground polygon never becomes metal");
    DumpsterSetup();kernel::W32(0x82936328,1);RejectDumpster("frontend excluded");
    DumpsterSetup();kernel::W8(0x829363E4,1);RejectDumpster("loading excluded");
    DumpsterSetup();kernel::W32(sections+118*24+8,465);RejectDumpster("different render section topology rejected");
    DumpsterSetup();kernel::W16(sections+118*24+16,47);RejectDumpster("different material index rejected");
    DumpsterSetup();kernel::W32(model+32+48*4,0);RejectDumpster("missing live material rejected");
    DumpsterSetup();kernel::W32(model+8,48);RejectDumpster("material array bounds retained");
    DumpsterSetup();kernel::W8(entries+39,1);RejectDumpster("nonopaque material association rejected");
    DumpsterSetup();kernel::W32(entries+32,model+512);RejectDumpster("unrelated render model cannot borrow material48");
    DumpsterSetup();kernel::W32(mesh+24,2);RejectDumpster("index buffer bounds retained");
    DumpsterSetup();kernel::W32(mesh+28,1);RejectDumpster("vertex buffer bounds retained");
    DumpsterSetup();kernel::W32(ib,0x80000000);RejectDumpster("unproven index mode rejected");
    DumpsterSetup();kernel::W32(decl+0x38,0);RejectDumpster("unproven position packing rejected");
    DumpsterSetup();Text(shader+256,"shaders\\translucent\\glow.fxo");RejectDumpster("unrelated shader cannot establish authored surface");
    DumpsterSetup();kernel::W32(value,0);RejectDumpster("unset live material surface cannot be invented");
    DumpsterSetup();kernel::W32(value,256);RejectDumpster("invalid live surface ID rejected");
    DumpsterSetup();denied=poly_vertices;RejectDumpster("unreadable brush vertices rejected");
    DumpsterSetup();denied=vertex_data;RejectDumpster("unreadable visible witness rejected");
    DumpsterSetup();change_world=true;RejectDumpster("world change during visible witness read rejected");
    DumpsterSetup();
    const auto& front_witness=dumpster_capture::witnesses[1];
    const uint32_t first=front_witness.triangle*3,index=kernel::R16(index_data+first*2),v=vertex_data+index*36;
    for(unsigned field=0;field<3;++field){const uint32_t old=kernel::R32(v+field*4);kernel::W32(v+field*4,old^1);RejectDumpster("different visible triangle fingerprint rejected");kernel::W32(v+field*4,old);}
    // Once the geometry association is proven, retain the authored material's
    // actual ID, instead of hardcoding Metal for a modified material asset.
    kernel::W32(value,31);Check(Dumpster(0x1E89,surface)&&surface==31,"live authored SurfaceFlags remains authoritative");
    DumpsterSetup();constexpr uint32_t many=0x400000;Commit(many,2333*48);std::memset(kernel::g_base+many,0,2333*48);
    std::memcpy(kernel::g_base+many+2331*48,kernel::g_base+entries,96);kernel::W16(regions+6,2333);kernel::W32(regions+16,many);
    const auto before=std::chrono::steady_clock::now();unsigned count=0;
    for(unsigned i=0;i<1000;++i)count+=Dumpster(0x1E89,surface);
    Check(count==1000,"bounded metadata lookup is repeatable without cached guest references");
    printf("dumpster brush +2333 entries +visible material: %.1f us/query (fixture, not live profiling)\n",std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-before).count()/1000);
}
}
