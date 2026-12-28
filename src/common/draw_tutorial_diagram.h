#pragma once
#include "tutorial_diagrams.h"
#include "controller_prompt_art.h"
#include <imgui_internal.h>
#include <algorithm>

namespace condemned2::tutorial {
// Original controller schematics. The game supplies the surrounding artwork,
// and the button faces come from the same atlas as the inline prompt glyphs.
template<class Glyph>
void DrawDiagram(ImDrawList* draw,const Diagram& d,bool ps,ImVec2 lo,ImVec2 hi,float alpha,Glyph glyph) {
    using Button=ControllerPromptButton;
    const float sx=(hi.x-lo.x)/800,sy=(hi.y-lo.y)/400,s=std::min(sx,sy);
    const auto point=[&](float x,float y){return ImVec2{lo.x+(400+x)*sx,hi.y+y*sy};};
    const float unit=d.width/360.f;
    const auto p=[&](float x,float y){return point(d.left+x*unit,d.top+y*unit);};
    const auto color=[&](int r,int g,int b){return IM_COL32(r,g,b,int(255*alpha));};
    const auto ink=color(15,14,15),steel=color(111,106,96),light=color(227,216,191);
    const auto red=color(243,40,30),dark=color(42,41,40);
    const auto line=[&](ImVec2 a,ImVec2 b,ImU32 col,float width){draw->AddLine(a,b,col,width*s);};
    const auto ring=[&](ImVec2 at,float r){draw->AddCircle(at,r*s,red,40,2.4f*s);};
    const auto shade=[&](int start,ImVec2 from,ImVec2 to,ImU32 a,ImU32 b){
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw,start,draw->VtxBuffer.Size,from,to,a,b);
    };
    const auto button=[&](Button id,ImVec2 at,float w,float h){
        glyph(id,{at.x-w*sx/2,at.y-h*sy/2},{at.x+w*sx/2,at.y+h*sy/2});
    };
    const bool block=d.frame==6,hook=d.frame==145,respond=d.frame==36,walk=d.frame==215;
    const bool left=!respond&&!walk&&d.frame!=165,right=!respond&&!walk&&d.frame!=155;

    // Front view. On PlayStation the sticks are symmetric. Switch Pro has a
    // raised left stick, with the directional pad below and to its right.
    const auto outline=[&] {
        draw->PathLineTo(p(70,34));
        draw->PathBezierCubicCurveTo(p(112,33),p(131,43),p(180,43));
        draw->PathBezierCubicCurveTo(p(229,43),p(248,33),p(290,34));
        draw->PathBezierCubicCurveTo(p(351,34),p(365,197),p(347,224));
        draw->PathBezierCubicCurveTo(p(321,258),p(292,195),p(260,177));
        draw->PathBezierCubicCurveTo(p(225,162),p(135,162),p(100,177));
        draw->PathBezierCubicCurveTo(p(68,195),p(39,258),p(13,224));
        draw->PathBezierCubicCurveTo(p(-5,197),p(9,34),p(70,34));
    };
    for(int x:{70,290}) {
        draw->AddRectFilled(p(x-25,11),p(x+25,57),ink,12*unit*s);
        draw->AddRect(p(x-24,12),p(x+24,55),steel,11*unit*s);
    }
    int first=draw->VtxBuffer.Size;
    outline();draw->PathFillConcave(ps?light:color(65,64,62));
    shade(first,p(250,44),p(160,236),ps?light:color(91,91,90),ps?color(130,115,92):color(33,32,34));
    outline();draw->PathStroke(ink,ImDrawFlags_Closed,3*unit*s);
    if(ps) {
        draw->PathLineTo(p(28,211));
        draw->PathBezierCubicCurveTo(p(82,106),p(104,171),p(108,45));
        draw->PathLineTo(p(252,45));
        draw->PathBezierCubicCurveTo(p(256,171),p(278,106),p(332,211));
        draw->PathBezierCubicCurveTo(p(274,145),p(86,145),p(28,211));
        draw->PathFillConcave(dark);
        first=draw->VtxBuffer.Size;
        draw->AddRectFilled(p(114,45),p(246,99),light,12*unit*s);
        shade(first,p(178,45),p(178,99),color(220,212,193),color(153,145,130));
        for(int x:{102,258})draw->AddRectFilled(p(x-4,58),p(x+4,74),ink,4*unit*s);
        for(int i=-2;i<=2;++i)draw->AddCircleFilled(p(180+7*i,111),1.7f*unit*s,steel);
        line(p(115,58),p(115,85),color(104,167,216),2);
        line(p(245,58),p(245,85),color(104,167,216),2);
    } else {
        for(int x:{50,310}) {
            const float end=x==50?76.f:284.f;
            line(p(x,143),p(end,172),ink,2);
            for(int i=0;i<4;++i)line(p(x-10,178+5*i),p(x+10,178+5*i),steel,1);
        }
        line(p(115,72),p(129,72),light,3);
        line(p(231,72),p(245,72),light,3);
        line(p(238,65),p(238,79),light,3);
        for(int x:{149,211})draw->AddCircleFilled(p(x,91),7*unit*s,ink);
    }
    const auto stick=[&](ImVec2 at) {
        draw->AddCircleFilled(at,29*unit*s,ink);
        const int rim=draw->VtxBuffer.Size;
        draw->AddCircleFilled(at,23*unit*s,steel);
        shade(rim,{at.x,at.y-22*unit*s},at,color(170,162,147),color(62,59,56));
        draw->AddCircleFilled(at,20*unit*s,dark);
        draw->AddCircle(at,16*unit*s,color(73,71,68),28,1.5f*s);
    };
    const auto move=ps?p(126,139):p(69,95);
    stick(move);stick(p(234,139));
    const float dx=ps?69:126,dy=ps?95:139;
    draw->AddRectFilled(p(dx-9,dy-26),p(dx+9,dy+26),ink,3*s);
    draw->AddRectFilled(p(dx-26,dy-9),p(dx+26,dy+9),ink,3*s);
    if(ps)draw->AddCircleFilled(p(dx,dy),9*unit*s,color(168,155,134));
    for(int dir:{-1,1}) {
        line(p(dx-4,dy+19*dir),p(dx+4,dy+19*dir),steel,1.5f);
        line(p(dx+19*dir,dy-4),p(dx+19*dir,dy+4),steel,1.5f);
    }
    const auto south=p(291,121);
    const float face=27*unit;
    button(Button::A,south,face,face);
    button(Button::B,p(316,96),face,face);
    button(Button::X,p(266,96),face,face);
    button(Button::Y,p(291,71),face,face);

    if(walk) {
        const float x=move.x,y=move.y-12*unit*s,u=unit*s;
        const auto green=color(113,201,54);
        draw->AddRectFilled({x-7*u,y-25*u},{x+7*u,y},green);
        draw->AddTriangleFilled({x-17*u,y-23*u},{x,y-41*u},{x+17*u,y-23*u},green);
        return;
    }
    if(respond) {
        const auto target=point(257,-230);
        ring(south,21*unit);
        const auto tip=ImVec2{target.x-82*s,target.y};
        line({south.x+21*unit*s,south.y},tip,red,3);
        draw->AddTriangleFilled(tip,{tip.x-13*s,tip.y-7*s},{tip.x-13*s,tip.y+7*s},red);
        draw->AddCircleFilled(target,68*s,ink);
        first=draw->VtxBuffer.Size;
        draw->AddCircle(target,61*s,light,60,12*s);
        shade(first,point(216,-285),point(291,-173),color(129,220,65),color(23,77,18));
        return; // The enlarged action icon is queued separately.
    }
    if(hook) {
        ring(move,30*unit);
        button(Button::LeftThumb,move,43*unit,43*unit);
    }
    const auto trigger=[&](bool is_left,float x,float y) {
        const auto center=p(is_left?70:290,20);
        const float r=31*unit;
        ring(center,r);
        button(is_left?Button::LeftTrigger:Button::RightTrigger,center,54*unit,33*unit);
        // The left cue runs above the pad so it never crosses the right cue.
        const auto end=point(x,y);
        const float corner=point(is_left?x-16.f:d.left+d.width+6.f,y).x;
        const auto a=ImVec2{center.x+(is_left?0:r*s),center.y-(is_left?r*s:0)};
        const auto b=ImVec2{a.x,is_left?center.y-45*unit*s:a.y};
        if(is_left)line(a,b,red,2);
        line(b,{corner,b.y},red,2);line({corner,b.y},{corner,end.y},red,2);
        line({corner,end.y},end,red,2);
        if(d.frame!=155&&d.frame!=165&&(!block||is_left))
            draw->AddTriangleFilled(end,{end.x-9*s,end.y-5*s},{end.x-9*s,end.y+5*s},red);
    };
    if(left)trigger(true,block?166:hook?118:d.frame==155?100:179,
                    block?-178:hook?-227:d.frame==155?-228:-255);
    if(right)trigger(false,block?150:hook?15:d.frame==165?78:39,
                     block?-178:hook?-125:d.frame==165?-144:-124);
}
}
