#pragma once
// The Start time page: did the last change help, the measured starts as bars, and what Windows recorded as slow.
#include "native_ui.hpp"
#include "../insight/startup_insight.hpp"
namespace start_times {
using namespace startup_insight;
using Day=std::wstring(*)(std::uint64_t);
inline std::wstring explain(const Timing& t,const Help& h,Day dated){
 if(!t.read)return L"The Windows start record could not be read (error "+std::to_wstring(t.error)+L"). It needs administrator rights.";
 if(t.error)return L"Windows stopped answering while its start record was read (error "+std::to_wstring(t.error)+L"). "+(t.boots.empty()?L"No starts were read.":L"Some starts may be missing, so nothing is compared.")+L" Refresh tries again.";
 if(t.boots.empty())return L"Windows has not measured a start on this PC yet.";
 if(h.state==Help::State::NoChange)return L"When you turn an item off or delay it, the starts before and after are compared here.";
 const auto starts=[](unsigned n){return n==1?std::wstring(L"1 start"):L"the "+std::to_wstring(n)+L" starts closest to the change";};
 const auto side=[&](unsigned n,std::uint32_t ms){return n?std::to_wstring(seconds(ms))+L" s on average ("+starts(n)+L")":std::wstring(L"no measured starts");};
 return L"Before "+dated(h.first)+L": "+side(h.before,h.beforeMs)+L". After: "+(h.after==wanted?std::to_wstring(seconds(h.afterMs))+L" s on average (the newest "+std::to_wstring(wanted)+L" starts)":side(h.after,h.afterMs))+L"."+(h.state==Help::State::Need?L" It takes "+std::to_wstring(wanted)+L" of each to tell.":L"");
}
inline std::wstring title(const Timing& t,const Help& h){return !t.read?L"The start record could not be read":t.error?L"The start record was read only in part":t.boots.empty()?L"No measured starts":helpTitle(h);}
// The same page in words, for screen readers.
inline std::wstring text(const Timing& t,const Help& h,Day dated){
 std::wstring out=title(t,h)+L". "+explain(t,h,dated);if(!t.boots.empty()){out+=L" Measured starts, newest first:";for(std::size_t i=0;i<t.boots.size()&&i<10;++i)out+=L" "+dated(t.boots[i].when)+L", "+std::to_wstring(seconds(t.boots[i].milliseconds))+L" seconds.";}
 if(!t.slow.empty()){out+=L" Recorded as slow:";for(std::size_t i=0;i<t.slow.size()&&i<8;++i)out+=L" "+t.slow[i].name+L", "+std::to_wstring(t.slow[i].times)+(t.slow[i].times==1?L" time.":L" times.");}
 return out;
}
inline void draw(HDC dc,RECT r,const Timing& t,const Help& h,bool scanned,Day dated){
 HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&r,back);DeleteObject(back);SetBkMode(dc,TRANSPARENT);
 const auto say=[&](const std::wstring& value,RECT at,HFONT font,COLORREF color,UINT format=DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS){const auto old=SelectObject(dc,font);SetTextColor(dc,color);DrawTextW(dc,value.c_str(),-1,&at,format|DT_NOPREFIX);SelectObject(dc,old);};
 if(!scanned){say(L"Reading the start record...",r,ui::body,ui::muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);return;}
 const int left=r.left+ui::d(8),right=r.right-ui::d(8);int y=r.top+ui::d(4);
 COLORREF tint=0,strong=0;ui::tone(t.error?2:h.state==Help::State::Faster?1:h.state==Help::State::Slower?2:0,tint,strong);
 say(title(t,h),RECT{left,y,right,y+ui::d(28)},ui::section,h.state==Help::State::Faster||h.state==Help::State::Slower?strong:ui::ink);y+=ui::d(30);
 {RECT need{left,y,right,y};const auto old=SelectObject(dc,ui::body);const auto words=explain(t,h,dated);DrawTextW(dc,words.c_str(),-1,&need,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);SelectObject(dc,old);say(words,RECT{left,y,right,need.bottom},ui::body,ui::muted,DT_LEFT|DT_WORDBREAK);y=need.bottom+ui::d(12);}
 if(t.boots.empty())return;
 {const RECT line{left,y,right,y+1};HBRUSH rule=CreateSolidBrush(ui::hairline());FillRect(dc,&line,rule);DeleteObject(rule);y+=ui::d(10);}
 const int head=y+ui::d(20);if(r.bottom-head<ui::d(90))return; // no room for bars: the list beside or below has every figure
 // Bars: oldest on the left. Starts from before the last change are pale, later ones in the accent colour.
 say(L"Measured starts, in seconds",RECT{left,y,right,head},ui::strong,ui::ink);
 const int step=ui::d(46),top=head+ui::d(24),bottom=r.bottom-ui::d(24);const auto count=std::min<std::size_t>({t.boots.size(),10,static_cast<std::size_t>(std::max(1,(right-left)/step))});
 std::uint32_t most=1;for(std::size_t i=0;i<count;++i)most=std::max(most,t.boots[i].milliseconds);
 if(bottom-top>ui::d(30)){
  const RECT base{left,bottom,left+static_cast<int>(count)*step,bottom+1};HBRUSH rule=CreateSolidBrush(ui::rule());FillRect(dc,&base,rule);DeleteObject(rule);
  for(std::size_t i=0;i<count;++i){const auto& boot=t.boots[count-1-i];const int x=left+static_cast<int>(i)*step,tall=std::max(ui::d(3),MulDiv(bottom-top,static_cast<int>(boot.milliseconds),static_cast<int>(most)));
   const bool old=h.state!=Help::State::NoChange&&boot.when<h.first;const RECT bar{x+ui::d(14),bottom-tall,x+step-ui::d(14),bottom};
   ui::roundRect(dc,bar,ui::d(3),old?ui::tokenColor(RGB(176,196,214),COLOR_WINDOW):ui::tokenColor(ui::accent,COLOR_HIGHLIGHT),ui::highContrast?GetSysColor(COLOR_WINDOWTEXT):CLR_NONE);
   say(std::to_wstring(seconds(boot.milliseconds)),RECT{x,bar.top-ui::d(19),x+step,bar.top-ui::d(1)},ui::captionFont,ui::ink,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
   auto date=dated(boot.when);if(const auto year=date.rfind(L' ');year!=date.npos)date.resize(year);say(date,RECT{x,bottom+ui::d(3),x+step,bottom+ui::d(21)},ui::captionFont,ui::muted,DT_CENTER|DT_VCENTER|DT_SINGLELINE);}
 }
}
}
