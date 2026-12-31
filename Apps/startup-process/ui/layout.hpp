#pragma once
#include <array>
#include <algorithm>
namespace startup_ui {
// Card is not a window: it is the white panel behind the filter, list and details.
enum Control {Heading,Subtitle,Banner,LocationsTab,FlaggedTab,TimesTab,SystemTab,UndoTab,Refresh,Filter,Entries,Details,Progress,Status,Add,Toggle,More,Delete,Undo,Close,Card,ShowWindows,Delay,Revert,Times,ControlCount};
struct Box {int x=0,y=0,w=0,h=0;bool shown=false;};
using Layout=std::array<Box,ControlCount>;
// Positions in 96-dpi units. details: an item is selected, so its details need room. banner: 56 when it has two lines. mode: 0 startup items (Add, Undo, Delay, Disable/Enable, More, Delete), 1 start time (one drawn page), 2 undo history (Recheck, More, Restore). Close is never shown: the window has its own and Esc closes.
inline Layout geometry(int w,int h,bool busy,int mode=0,bool system=false,bool details=true,int banner=44){Layout g;constexpr int pad=24;const int width=std::max(1,w-2*pad);
 const auto at=[&](Control id,int x,int top,int cw,int ch){g[id]={x,top,cw,ch,true};};
 const bool low=h<620;const int lift=low?24:0,down=banner-44-lift; // a low window gives the subtitle's line to the list
 at(Heading,80,low?18:12,std::max(1,w-80-pad-104),34);if(!low)at(Subtitle,80,48,std::max(1,w-80-pad-104),23);at(Refresh,w-pad-96,20,96,36);
 at(Banner,pad,84-lift,width,banner);
 constexpr int tabWidths[]={112,160,92,76,106};int x=pad;for(int i=0;i<5;++i){at(static_cast<Control>(LocationsTab+i),x,136+down,tabWidths[i],34);x+=tabWidths[i]+6;}
 const int fw=std::min(220,w-pad-602);const bool filterOnTabs=!system&&fw>=160; // the five tabs end at x=594; a narrower window keeps the filter in the card
 const bool shortWindow=low&&mode!=1; // a short window gives the count line and part of the details to the list
 const int statusTop=h-36,actionTop=shortWindow?h-12-34:statusTop-8-34,cardTop=182+down,cardBottom=actionTop-12;
 if(!shortWindow)at(Status,pad,statusTop,width,20);
 if(mode==1){const int bottom=statusTop-12;at(Card,pad,cardTop,width,std::max(1,bottom-cardTop));const int bar=busy?84+8:0;
  const int inside=std::max(1,width-24),tall=std::max(1,bottom-cardTop-24-bar),chart=inside*56/100; // the chart left and its figures right, or the figures under the words
  if(inside>=640){at(Times,pad+12,cardTop+12,chart,tall);at(Entries,pad+12+chart+12,cardTop+12,inside-chart-12,tall);}
  else{const int words=std::min(92,tall/2);at(Times,pad+12,cardTop+12,inside,words);at(Entries,pad+12,cardTop+12+words+6,inside,std::max(1,tall-words-6));}
  if(busy)at(Progress,pad+12,bottom-12-84,std::max(1,width-24),84);return g;}
 const int detailsHeight=busy?84:!details?0:shortWindow?34:48; // two lines; the list columns already show name, publisher and command
 const int inner=pad+12,innerWidth=std::max(1,width-24),listTop=filterOnTabs?cardTop+12:cardTop+12+32+8,listBottom=cardBottom-12-(detailsHeight?detailsHeight+8:0);
 at(Card,pad,cardTop,width,std::max(1,cardBottom-cardTop));
 if(filterOnTabs)at(Filter,w-pad-fw,136+down,fw,34);else at(Filter,inner,cardTop+12,std::min(320,innerWidth),32);
 if(system)at(ShowWindows,inner+g[Filter].w+16,cardTop+12,200,32);
 at(Entries,inner,listTop,innerWidth,std::max(1,listBottom-listTop));
 if(busy)at(Progress,inner,cardBottom-12-detailsHeight,innerWidth,detailsHeight);else if(detailsHeight)at(Details,inner,cardBottom-12-detailsHeight,innerWidth,detailsHeight);
 // Action row, right to left: the primary action, More, then the toggle. Add sits at the left.
 int right=pad+width;const auto back=[&](Control id,int cw){right-=cw;at(id,right,actionTop,cw,34);right-=8;};
 if(mode==0&&!system){back(Delete,84);back(More,76);back(Toggle,104);back(Delay,84);at(Add,pad,actionTop,108,34);at(Revert,pad+116,actionTop,76,34);}
 else if(mode==2){back(Undo,104);back(More,88);back(Toggle,104);}
 else back(More,88);
 return g;
}
}
