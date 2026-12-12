#pragma once
#include <gdiplus.h>
#include <string>

namespace ui {
using namespace Gdiplus;
using S = std::wstring;
constexpr unsigned ink=0x1b2339, muted=0x637088, purple=0x4c52db, edge=0xe2e6ef, white=0xffffff;
inline Color col(unsigned c) { return Color(0xff000000|c); }
struct Box {
    float x,y,w,h;
    bool has(float a,float b) const { return a>=x && b>=y && a<x+w && b<y+h; }
    Box expand(float n) const { return {x-n,y-n,w+n*2,h+n*2}; }
};
struct Canvas {
    Graphics g;
    Canvas(HDC dc,float scale):g(dc) {
        g.SetPageUnit(UnitPixel);
        g.ScaleTransform(scale,scale);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.Clear(col(0xf7f8fc));
    }
    void box(Box r,float radius,unsigned fill,unsigned stroke=0,float weight=1,bool dash=false) {
        GraphicsPath p;
        auto [x,y,w,h]=r;
        float a=2*radius;
        p.AddArc(x,y,a,a,180,90); p.AddArc(x+w-a,y,a,a,270,90);
        p.AddArc(x+w-a,y+h-a,a,a,0,90); p.AddArc(x,y+h-a,a,a,90,90);
        p.CloseFigure();
        if (fill) { SolidBrush b(col(fill)); g.FillPath(&b,&p); }
        if (stroke) {
            Pen pen(col(stroke),weight);
            if (dash) { float pattern[]{5,4}; pen.SetDashPattern(pattern,2); }
            g.DrawPath(&pen,&p);
        }
    }
    void line(float x,float y,float u,float v,unsigned color,float thickness=1) {
        Pen pen(col(color),thickness);
        pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
        g.DrawLine(&pen,x,y,u,v);
    }
    void dot(float x,float y,float r,unsigned c) {
        SolidBrush b(col(c));
        g.FillEllipse(&b,x-r,y-r,r*2,r*2);
    }
    void text(const S& t, Box r, float sz, unsigned color=ink, bool bold=false,
              StringAlignment align=StringAlignmentNear,bool path=false,const wchar_t* face=L"Microsoft YaHei UI") {
        Font font(face,sz,bold?FontStyleBold:FontStyleRegular,UnitPixel);
        SolidBrush brush(col(color));
        StringFormat fmt;
        fmt.SetAlignment(align);
        fmt.SetLineAlignment(StringAlignmentCenter);
        fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(path?StringTrimmingEllipsisPath:StringTrimmingEllipsisCharacter);
        g.DrawString(t.c_str(),-1,&font,RectF(r.x,r.y,r.w,r.h),&fmt,&brush);
    }
    void center(const S& t, Box r,float sz,unsigned color=ink,bool bold=false) {
        text(t,r,sz,color,bold,StringAlignmentCenter);
    }
    void folder(float x,float y,unsigned c) {
        line(x,y+3,x,y+15,c,1.6); line(x,y+3,x+6,y+3,c,1.6);
        line(x+6,y+3,x+9,y+6,c,1.6); line(x+9,y+6,x+17,y+6,c,1.6);
        line(x+17,y+6,x+17,y+15,c,1.6); line(x,y+15,x+17,y+15,c,1.6);
    }
    void spark(float x,float y,float a,unsigned c) {
        PointF pts[]={{x,y-a},{x+a*.3f,y-a*.3f},{x+a,y},{x+a*.3f,y+a*.3f},
                      {x,y+a},{x-a*.3f,y+a*.3f},{x-a,y},{x-a*.3f,y-a*.3f}};
        SolidBrush brush(col(c));
        g.FillPolygon(&brush,pts,8);
    }
    void paper(float cx,float cy,float angle,unsigned base,unsigned tone,const S& label) {
        auto state=g.Save();
        g.TranslateTransform(cx,cy);
        g.RotateTransform(angle);
        box({-25, -30,54,68},8,0xe1e6fa);
        box({-27, -34,54,68},8,white,0xd7def4);
        box({-17,-24,34,21},3,tone);
        if (label==L"P") {
            dot(0,-13,7,base);
            line(0,-13,0,-21,white,1.6); line(0,-13,8,-13,white,1.6);
        } else if (label==L"X") {
            for (int i=0;i<3;++i) line(float(-10+i*10),-24,float(-10+i*10),-3,white,1.5);
            for (int i=0;i<2;++i) line(-17,float(-17+i*7),17,float(-17+i*7),white,1.5);
        } else {
            for (int i=0;i<3;++i) line(-11,float(-19+i*5),i==2?4:11,float(-19+i*5),base,2);
        }
        line(-14,7,15,7,tone,3); line(-14,14,15,14,tone,3); line(-14,21,8,21,tone,3);
        box({-14,-1,28,28},6,base);
        text(label,{-14,-2,28,28},17,white,true,StringAlignmentCenter,false,L"Segoe UI");
        g.Restore(state);
    }
    void art(float x,float y) {
        SolidBrush shadow(col(0xe6eafa));
        g.FillEllipse(&shadow,x-91,y+37,182.f,11.f);
        paper(x-48,y+5,-14,0xdb5d32,0xffded1,L"P");
        paper(x+48,y+5,14,0x148860,0xa7e5cb,L"X");
        paper(x,y-7,0,0x2f66d8,0xc4dcff,L"W");
        spark(x+83,y-33,9,0x726ef0); spark(x-85,y-18,6,0x73acef);
        dot(x-63,y-39,3,0xf7af68); dot(x+93,y-7,2.5,0x66caae);
    }
};
}
