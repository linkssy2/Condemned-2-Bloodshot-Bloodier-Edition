#pragma once
#include "native_gfx.h"
#include <vector>

namespace condemned2::tutorial {

// Sprite 125 places one still illustration at depth 8. The chain meter
// instead uses depth 9 and has a separate text caption at depth 10.
struct Illustration {
    unsigned frame, shape;
    unsigned depth() const { return frame==76?9:8; }
    std::string name() const {
        if(frame==36)return "__pc_response";
        if(frame==185)return "__pc_forensic";
        return "__pc_pad_"+std::to_string(frame);
    }

    // Left and right label centres, measured on the original splatters.
    struct Labels { double left, right, y; };
    Labels labels() const {
        if(frame==76)return {-202,104,-198};
        if(frame==205)return {-147,139,-208};
        return {-165,150,-182};
    }

    // Retain only the artwork beside the pad. These paths are on a private
    // duplicate of the picture, never on the text, backdrop or dismiss clip.
    template<class Polygon> bool keep_art(Polygon polygon) const {
        switch(frame) {
        case 36: case 185: {
            // Keep the existing keyboard and forensic button cutouts, including
            // the crow button's desaturated rim and filtered texel footprint.
            const bool forensic=frame==185;
            const double x=forensic?9.5:257,y=forensic?-226.25:-230,r=forensic?21.5:55;
            if(!polygon({{-640,-720},{640,-720},{640,y-r},{-640,y-r}})||
               !polygon({{-640,y+r},{640,y+r},{640,0},{-640,0}})||
               !polygon({{-640,y-r},{x-r,y-r},{x-r,y+r},{-640,y+r}})||
               !polygon({{x+r,y-r},{640,y-r},{640,y+r},{x+r,y+r}}))return false;
            for(int sx:{-1,1})for(int sy:{-1,1}) {
                std::vector<std::pair<double,double>> points{{x+sx*r,y+sy*r}};
                for(unsigned i=0;i<=16;++i) {
                    const double a=i*3.14159265358979323846/32;
                    points.emplace_back(x+sx*r*std::cos(a),y+sy*r*std::sin(a));
                }
                if(!polygon(points))return false;
            }
            return true;
        }
        case 6:   return polygon({{171,-460},{512,-460},{512,0},{171,0}});
        case 11:  return polygon({{183,-470},{512,-470},{512,0},{44,0},{44,-190},{183,-190}});
        case 145: return polygon({{120,-340},{256,-340},{256,0},{18,0},{18,-166},{120,-166}});
        case 155: return polygon({{94,-340},{256,-340},{256,0},{94,0}});
        case 165: return polygon({{75,-340},{256,-340},{256,0},{75,0}});
        case 76: case 205: case 235: {
            // Remove only the LT and RT lettering. Leave the two paddles,
            // surrounding splatters and the character/screenshot untouched.
            const auto [left,right,y]=labels();
            const double top=y-17,bottom=y+17;
            return polygon({{-640,-720},{640,-720},{640,top},{-640,top}})&&
                   polygon({{-640,bottom},{640,bottom},{640,0},{-640,0}})&&
                   polygon({{-640,top},{left-25,top},{left-25,bottom},{-640,bottom}})&&
                   polygon({{left+25,top},{right-25,top},{right-25,bottom},{left+25,bottom}})&&
                   polygon({{right+25,top},{640,top},{640,bottom},{right+25,bottom}});
        }
        default:return false;
        }
    }
};

// The caller retains parent and reserves 0x90 bytes outside Movie's marshalling
// area. This only creates the private empty mask; the caller checks its live path.
inline bool CreateMask(gfx::Movie& movie, uint32_t scratch, uint32_t parent,
                       const std::string& name, double depth) {
    auto readable=[](uint32_t p,uint32_t n) {
        return p&&n&&p<=UINT32_MAX-n&&mem::IsCommitted(p)&&mem::IsCommitted(p+n-1);
    };
    if(name.empty()||name.size()>63||name.find('\0')!=std::string::npos||
       !std::isfinite(depth)||depth<0||depth>=1048576||std::floor(depth)!=depth||
       !readable(scratch,0x90)||!readable(parent,425)||
       movie.Native(0x82287AE0,{parent+100})!=parent)return false;
    const uint32_t view=kernel::R32(movie.Object()+4);
    if(!readable(view,40))return false;
    const uint32_t root=kernel::R32(view+36);
    if(!readable(root,4))return false;
    const uint32_t table=kernel::R32(root);
    if(!readable(table,68)||!kernel::R32(table+64))return false;
    const uint32_t environment=uint32_t(movie.Native(kernel::R32(table+64),{root}));
    if(!readable(environment,136))return false;
    const uint32_t strings=kernel::R32(environment+132);
    if(!readable(strings,536))return false;
    std::memset(kernel::HostPtr(scratch),0,0x90);
    std::memcpy(kernel::HostPtr(scratch),name.c_str(),name.size()+1);
    const uint32_t node=uint32_t(movie.Native(0x822775E8,{strings+532,scratch}));
    if(!readable(node,16)||kernel::R32(node)==UINT32_MAX)return false;
    const uint32_t handle=scratch+0x40,number=scratch+0x48,result=scratch+0x50,call=scratch+0x60;
    kernel::W32(node,kernel::R32(node)+1);
    kernel::W32(handle,node);
    kernel::W64(number,std::bit_cast<uint64_t>(depth));
    // TU82236410 pushes arguments in reverse; TU8227CC90 indexes them backwards.
    movie.Native(0x82235500,{environment,number});
    movie.Native(0x82233C50,{environment+8,handle});
    const uint32_t current=kernel::R32(environment+8),base=kernel::R32(environment+12),
                   pages=kernel::R32(environment+32);
    const int64_t delta=int64_t(current)-base;
    const int64_t index=delta/16+(int64_t(pages)-1)*32;
    bool created=false;
    if(readable(current,16)&&pages&&delta>=0&&delta%16==0&&index>=1&&index<=UINT32_MAX) {
        // Exact FnCall layout from TU8225E078. No FunctionRef is owned here.
        kernel::W32(call,0x8200C334);kernel::W32(call+4,result);
        kernel::W32(call+8,parent+100);kernel::W32(call+24,environment);
        kernel::W32(call+28,2);kernel::W32(call+32,uint32_t(index));
        movie.Native(0x82257210,{call});
        created=kernel::R8(result)==6&&kernel::R32(result+4)!=0;
    }
    movie.Native(0x82235340,{environment+8,2});
    if(kernel::R8(result)>=4)movie.Native(0x8227BF48,{result});
    kernel::W32(node,kernel::R32(node)-1);
    if(!kernel::R32(node))movie.Native(0x82277360,{node});
    return created;
}
}
