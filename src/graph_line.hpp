#pragma once
// One graph style for Fixmere Monitor, WDIAG and Fixmere Sensors: a colour for each kind of value, a thin line with a
// soft fill and a dot at the current value, and the card that holds it. Include after native_ui.hpp.
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>
namespace graph {
enum class Metric {Cpu,Memory,Gpu,Disk,Network,Temperature,Power,Count};
// Each is at least 4.2:1 on white, so the thin line stays readable. A value past its limit gets words, not another colour.
inline COLORREF colour(Metric m){
 static constexpr COLORREF all[]={RGB(11,127,171),RGB(118,81,184),RGB(47,128,72),RGB(178,106,0),RGB(59,98,196),RGB(181,72,42),RGB(168,67,122)};
 static_assert(sizeof(all)/sizeof(all[0])==static_cast<std::size_t>(Metric::Count),"one colour for each metric");
 return ui::tokenColor(all[static_cast<std::size_t>(m)],COLOR_WINDOWTEXT);
}
struct Point {float x,y;}; // the layout of a GDI+ PointF
// The line's points, oldest first. gap() ends a run: what was not read is not drawn.
struct Trace {
 std::vector<std::vector<Point>> runs;bool open=false;
 void add(double x,double y){if(!open){runs.emplace_back();open=true;}runs.back().push_back({static_cast<float>(x),static_cast<float>(y)});}
 void gap(){open=false;}
};
enum class Dash {Solid,Dashed,Dotted};
struct Style {COLORREF colour=0;Dash dash=Dash::Solid;bool fill=true,now=true;float dot=3.5f;}; // now: the last point is the current value
inline float px(float at96){return at96*static_cast<float>(ui::dpi)/96.f;}
inline void line(HDC dc,LONG bottom,const Trace& trace,const Style& s){
 if(trace.runs.empty())return;
 constexpr float width=1.5f;const Point last=trace.runs.back().back();
 auto& g=ui::gdip();void* canvas=nullptr;
 // High contrast keeps plain GDI: whole pixels in the system colour. So does WinPE without gdiplus.dll.
 if(!ui::highContrast&&g.ok&&g.DrawLines&&g.FillPolygon&&g.LineBrush&&g.FillEllipse&&g.FromHDC(dc,&canvas)==0){
  g.Smoothing(canvas,4);
  const auto disc=[&](Point at,float radius,COLORREF c){void* brush=nullptr;if(g.SolidFill(ui::argb(c),&brush)==0){g.FillEllipse(canvas,brush,at.x-radius,at.y-radius,2*radius,2*radius);g.DeleteBrush(brush);}};
  if(s.fill){
   float top=static_cast<float>(bottom);for(const auto& run:trace.runs)for(const auto& p:run)top=std::min(top,p.y);
   const Point from{0.f,top-1.f},to{0.f,static_cast<float>(bottom)+1.f};const DWORD rgb=ui::argb(s.colour)&0xffffffu;void* brush=nullptr;
   if(g.LineBrush(&from,&to,0x38000000u|rgb,0x05000000u|rgb,3,&brush)==0){ /* 22% at the highest point, 2% at the base */
    for(const auto& run:trace.runs){if(run.size()<2)continue;auto area=run;area.push_back({run.back().x,static_cast<float>(bottom)});area.push_back({run.front().x,static_cast<float>(bottom)});g.FillPolygon(canvas,brush,area.data(),static_cast<int>(area.size()),0);}
    g.DeleteBrush(brush);
   }
  }
  void* pen=nullptr;
  if(g.Pen(ui::argb(s.colour),px(width),2,&pen)==0){
   if(s.dash!=Dash::Solid&&g.DashStyle)g.DashStyle(pen,s.dash==Dash::Dashed?1:2);
   if(g.LineJoin)g.LineJoin(pen,2);
   for(const auto& run:trace.runs)if(run.size()>1)g.DrawLines(canvas,pen,run.data(),static_cast<int>(run.size()));else if(!s.now||&run!=&trace.runs.back())disc(run.front(),px(width/2),s.colour);
   g.DeletePen(pen);
  }
  if(s.now&&s.dot>0.f){disc(last,px(s.dot+1.5f),ui::white);disc(last,px(s.dot),s.colour);}
  g.DeleteGraphics(canvas);return;
 }
 const LOGBRUSH ink{BS_SOLID,s.colour,0};const DWORD dashes[]={DWORD(ui::d(7)),DWORD(ui::d(4))},dots[]={DWORD(ui::d(2)),DWORD(ui::d(4))};
 const DWORD* pattern=s.dash==Dash::Dashed?dashes:s.dash==Dash::Dotted?dots:nullptr;
 HPEN pen=ExtCreatePen(PS_GEOMETRIC|PS_ENDCAP_FLAT|PS_JOIN_ROUND|(pattern?PS_USERSTYLE:PS_SOLID),DWORD(std::max(1,ui::d(1))),&ink,pattern?2:0,pattern);if(!pen)return;
 const auto oldPen=SelectObject(dc,pen);std::vector<POINT> points;
 for(const auto& run:trace.runs){points.clear();for(const auto& p:run)points.push_back({std::lround(p.x),std::lround(p.y)});if(points.size()>1)Polyline(dc,points.data(),static_cast<int>(points.size()));else SetPixelV(dc,points[0].x,points[0].y,s.colour);}
 SelectObject(dc,oldPen);DeleteObject(pen);
 if(s.now&&s.dot>0.f){const int r=std::max(1,static_cast<int>(px(s.dot))),x=static_cast<int>(std::lround(last.x)),y=static_cast<int>(std::lround(last.y));ui::roundRect(dc,RECT{x-r,y-r,x+r+1,y+r+1},r,s.colour,CLR_NONE);}
}
// The part of a plot the line may use, so its dot is never cut off.
inline RECT room(RECT r){const int edge=ui::d(5);return {r.left,r.top+edge,r.right-edge,r.bottom-edge};}
// A short piece of a line, for a legend.
inline void sample(HDC dc,int x,int y,int length,COLORREF colour,Dash dash){Trace t;t.add(x,y);t.add(x+length,y);line(dc,y,t,{colour,dash,false,false});}

struct Card {
 std::wstring name,shortName,value,sub;COLORREF colour=0; // shortName: used when the full name does not fit beside the value
 int level=0;                                             // 2 or 3: sub is a warning, shown as a chip
 bool chosen=false,hover=false;
};
// The card without its line. Returns where the line goes; empty when the card is too low for one.
inline RECT card(HDC dc,RECT r,const Card& c){
 const int height=r.bottom-r.top;const bool flat=height<ui::d(46),tall=height>=ui::d(76);
 ui::roundRect(dc,r,ui::d(8),c.chosen||c.hover?ui::tintAccent():ui::white,c.chosen?c.colour:ui::hairline(),c.chosen?static_cast<float>(ui::d(2)):1.f);
 SetBkMode(dc,TRANSPARENT);
 const auto wide=[&](const std::wstring& text,HFONT font){const auto old=SelectObject(dc,font);SIZE size{};GetTextExtentPoint32W(dc,text.c_str(),static_cast<int>(text.size()),&size);SelectObject(dc,old);return static_cast<int>(size.cx);};
 const auto write=[&](const std::wstring& text,RECT at,HFONT font,COLORREF ink,UINT align){const auto old=SelectObject(dc,font);SetTextColor(dc,ink);DrawTextW(dc,text.c_str(),-1,&at,align|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(dc,old);};
 const int inset=ui::d(tall?12:8);const RECT head{r.left+inset,r.top+ui::d(flat?0:6),r.right-inset,flat?r.bottom:r.top+ui::d(28)};
 // The largest value that leaves the name whole: the full name first, then the short one.
 const auto fits=[&](const std::wstring& name,HFONT font){return wide(name,ui::strong)+wide(c.value,font)+ui::d(6)<=head.right-head.left;};
 const HFONT big=tall&&fits(c.name,ui::section)?ui::section:fits(c.shortName.empty()?c.name:c.shortName,ui::strong)?ui::strong:ui::captionFont;
 const int left=std::max(0,static_cast<int>(head.right-head.left)-wide(c.value,big)-ui::d(6));
 write(!c.shortName.empty()&&wide(c.name,ui::strong)>left?c.shortName:c.name,RECT{head.left,head.top,head.left+left,head.bottom},ui::strong,ui::ink,DT_LEFT);
 COLORREF tint,warning;ui::tone(c.level,tint,warning);
 write(c.value,head,big,c.level>=2&&!tall?warning:ui::ink,DT_RIGHT); /* a low card has no room for the words */
 const RECT under{head.left,head.bottom,head.right,head.bottom+ui::d(17)};
 if(tall&&c.level>=2)ui::chip(dc,RECT{under.left,under.top+ui::d(2),under.right,under.bottom+ui::d(4)},c.sub,c.level,true);else if(tall)write(c.sub,under,ui::captionFont,ui::muted,DT_LEFT);
 if(flat)return {};
 return room({head.left,tall?under.bottom:head.bottom,head.right,r.bottom-ui::d(4)});
}
}
