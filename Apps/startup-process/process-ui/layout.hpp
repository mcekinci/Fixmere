#pragma once
#include <array>
#include <algorithm>
namespace processes_ui {
/* The controls, then the commands that live only in the Options menu and the row menu (they have no window). */
enum Control {Heading,Status,Filter,FindScope,FindRun,SaveReport,Options,Cancel,Notice,
 TabCpu,TabMemory,TabDisk,TabGpu,TabNetwork,TabAll,TabApps,TabBackground,TabServices,AttentionCard,
 Entries,Selected,Chart,Findings,PaneCombo,Reveal,Copy,Details,OpenFolder,ShowDetails,End,EndTree,ControlCount,
 Refresh=ControlCount,RateFast,RateNormal,RateSlow,RatePaused,ShowExited,ShowPath,Reset,ClearHistory,MeasureLatency,CrashHistory,Properties,SortFirst /* one for each Sort */};
enum Column {NameColumn,PidColumn,CpuColumn,MemoryColumn,IoColumn,PublisherColumn,PathColumn,UserColumn,ColumnCount};
inline constexpr int columnPadding=8,barWidth=40,rowHeight=44;
inline constexpr wchar_t ioWidthSample[]=L"999.9 KB/s";
/* valueWidth: the widest reading in pixels ("999.9 KB/s"). The publisher (or path) gives up its place first, so names stay readable. */
inline std::array<int,ColumnCount> processColumns(int room,int dpi,int valueWidth,bool path){
 const auto px=[dpi](int dip){return (dip*dpi+48)/96;};
 std::array<int,ColumnCount> widths{};
 const bool roomy=room>=px(640);const int bar=roomy?px(barWidth+6):0,edge=2*px(columnPadding);
 widths[PidColumn]=px(66); /* six digits */
 widths[CpuColumn]=bar+px(48)+edge;
 widths[MemoryColumn]=bar+px(56)+edge;
 widths[IoColumn]=bar+valueWidth+edge;
 widths[UserColumn]=0; /* the user is never read, so the column would only say "Not read" */
 int remaining=room;for(int width:widths)remaining-=width;
 remaining=std::max(0,remaining);
 if(!path&&remaining<px(330)){widths[NameColumn]=remaining;return widths;} /* the status then stands under the name, and the details show the publisher */
 widths[NameColumn]=std::min(px(340),remaining*11/20);
 widths[path?PathColumn:PublisherColumn]=remaining-widths[NameColumn];
 return widths;
}
struct Box {int x=0,y=0,w=0,h=0;bool shown=false;};
using Layout=std::array<Box,ControlCount>;
/* What the texts and the state ask of the layout, in DIPs. */
struct Fit {int title=130;std::array<int,5> tabs{56,64,116,178,136};bool find=false,details=false,chosen=true,findings=false;};
struct Surface {Layout boxes;Box listCard,railCard;bool wide=false,tight=false;};
inline constexpr Control resourceCards[]={TabCpu,TabMemory,TabDisk,TabGpu,TabNetwork};
inline constexpr Control listTabs[]={TabAll,TabApps,TabBackground,TabServices,AttentionCard};
/* One toolbar row, the answer line, five resource cards, the list card with its tabs, and the panel of the chosen process: right of
   the list when wide, under it when narrow. A narrow and low window has no panel; there the details stand where the list was. */
inline Surface surface(int w,int h,const Fit& fit={}){
 Surface s;auto& g=s.boxes;const int pad=16,gap=8,row=30;
 const auto at=[&](Control id,int x,int top,int cw,int ch){g[id]={x,top,std::max(1,cw),std::max(1,ch),true};};
 s.wide=w>=900;s.tight=!s.wide&&h<600;const bool low=h<560,tall=h>=680&&s.wide;
 at(Options,w-pad-34,12,34,row);at(SaveReport,g[Options].x-gap-100,12,100,row);
 int right=g[SaveReport].x-gap;if(fit.find||(s.tight&&fit.details)){at(FindRun,right-84,12,84,row);right-=84+gap;}
 at(FindScope,right-112,12,112,row);right-=112+gap;
 if(s.wide){const int find=std::min(240,w-690);at(Filter,right-find,12,find,row);at(Heading,52,7,fit.title,22);
  at(Cancel,g[Filter].x-gap-72,12,72,row);at(Status,52,29,g[Cancel].x-gap-52,18);
 }else at(Filter,52,12,right-52,row);
 int y=50;const int banner=tall?56:38;at(Notice,pad,y,w-2*pad,banner);y+=banner+gap;
 const int cardHeight=tall?92:low?34:56,cardWidth=(w-2*pad-4*gap)/5;int cx=pad;
 for(auto id:resourceCards){at(id,cx,y,id==TabNetwork?w-pad-cx:cardWidth,cardHeight);cx+=cardWidth+gap;}
 y+=cardHeight+(low?gap:10);
 const int bottom=h-12,rail=s.wide?std::clamp(w/4,260,350):0,room=bottom-y;
 s.listCard={pad,y,s.wide?w-2*pad-rail-10:w-2*pad,s.wide||s.tight?room:(room-10)*(fit.details?42:58)/100,true};
 const int left=s.listCard.x+8,edge=s.listCard.x+s.listCard.w-8;int top=y+8;
 int asked=4*4;for(int width:fit.tabs)asked+=width;const int offered=edge-left;cx=left;
 for(std::size_t i=0;i<5;++i){const int cw=asked>offered?(fit.tabs[i]*(offered-16))/(asked-16):fit.tabs[i];at(listTabs[i],cx,top,cw,row);cx+=cw+4;}
 top+=row+6;
 int listBottom=s.listCard.y+s.listCard.h-8;
 if(!s.wide){at(Cancel,edge-72,listBottom-24,72,24);at(Status,left+4,listBottom-24,g[Cancel].x-gap-left-4,24);listBottom-=28;}
 at(Entries,left,top,edge-left,listBottom-top);
 if(s.tight){
  if(fit.details){for(auto id:listTabs)g[id].shown=false;g[Entries].shown=false;
   at(PaneCombo,left,y+8,150,row);at(Reveal,left+158,y+8,34,row);at(Copy,left+200,y+8,34,row);at(Details,left+4,top,edge-left-8,listBottom-top);}
  return s;
 }
 s.railCard=s.wide?Box{w-pad-rail,y,rail,room,true}:Box{pad,s.listCard.y+s.listCard.h+10,w-2*pad,bottom-(s.listCard.y+s.listCard.h+10),true};
 const int rl=s.railCard.x+12,rr=s.railCard.x+s.railCard.w-12;int ty=s.railCard.y+10,rb=s.railCard.y+s.railCard.h-12;
 if(fit.chosen){ /* four actions: one line when the panel is broad, else two by two */
  const bool line=!s.wide;const int each=(rr-rl-(line?3:1)*gap)/(line?4:2);int n=0;rb-=line?32:72;
  for(auto id:{OpenFolder,ShowDetails,End,EndTree}){at(id,rl+(line?n:n%2)*(each+gap),rb+(line?0:n/2*40),each,32);++n;}
  rb-=10;
 }
 if(rb-ty>=160||(!fit.details&&rb-ty>=100)){at(Selected,rl,ty,rr-rl,46);ty+=52;}
 if(fit.details){at(PaneCombo,rl,ty,150,row);at(Copy,rr-34,ty,34,row);at(Reveal,rr-34-6-34,ty,34,row);ty+=36;at(Details,rl,ty,rr-rl,rb-ty);return s;}
 if(fit.findings&&rb-ty>=130){at(Findings,rl,rb-64,rr-rl,64);rb-=72;}
 if(rb-ty>=36)at(Chart,rl,ty,rr-rl,rb-ty);
 return s;
}
inline Layout geometry(int w,int h,const Fit& fit={}){return surface(w,h,fit).boxes;}
}
