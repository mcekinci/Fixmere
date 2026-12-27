#include "layout.hpp"
#include <cstdio>
int main(){using namespace startup_ui;unsigned failures=0;
 for(int w:{640,800,1000})for(int h:{560,720})for(bool busy:{false,true})for(int tab:{0,1,2,3})for(bool details:{true,false})for(int banner:{44,56}){
  const bool system=tab==3;const int mode=system?0:tab;
  const auto g=geometry(w,h,busy,mode,system,details,banner);
  if(mode==1){if(!g[Times].shown||g[Times].h<60||g[Entries].h<(h<620&&busy?20:100)||!g[Entries].shown||g[Filter].shown||g[Toggle].shown||g[Progress].shown!=busy)++failures;}else{if(!g[Banner].shown||!g[Entries].shown||g[Close].shown||g[Entries].h<60||g[Progress].shown!=busy||g[Details].shown!=(details&&!busy)||g[Banner].h!=banner)++failures;
  if(!busy&&details&&g[Details].h!=(h<620?34:48))++failures;const bool wide=w>=800;
  if((!system&&wide)!=(g[Filter].y<g[Card].y)||g[Filter].w<160)++failures; // the filter sits on the tab row when it fits, except on System, where the switch needs the card row
  if(system!=g[ShowWindows].shown||(system&&(g[Add].shown||g[Toggle].shown||g[Delete].shown)))++failures;
  if(mode==0&&!system&&(!g[Add].shown||!g[Toggle].shown||!g[Delete].shown||!g[Delay].shown||!g[Revert].shown||g[Undo].shown))++failures;
  if(mode==2&&(g[Add].shown||g[Delete].shown||!g[Undo].shown||!g[Toggle].shown))++failures;}
  const auto& card=g[Card];for(const auto id:{Filter,ShowWindows,Entries,Details,Progress,Times})if(g[id].shown&&!(id==Filter&&g[id].y<card.y)&&(g[id].x<card.x||g[id].y<card.y||g[id].x+g[id].w>card.x+card.w||g[id].y+g[id].h>card.y+card.h))++failures;
  for(std::size_t i=0;i<g.size();++i)if(g[i].shown&&i!=Card){const auto a=g[i];if(a.x<0||a.y<0||a.w<1||a.h<1||a.x+a.w>w||a.y+a.h>h)++failures;
   for(std::size_t j=0;j<i;++j)if(g[j].shown&&j!=Card){const auto b=g[j];if(a.x<b.x+b.w&&a.x+a.w>b.x&&a.y<b.y+b.h&&a.y+a.h>b.y)++failures;}}
 }
 std::printf("%s layout (%u failures)\n",failures?"FAIL":"PASS",failures);return failures?1:0;
}
