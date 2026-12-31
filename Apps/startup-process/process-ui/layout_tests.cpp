#include "layout.hpp"
#include <cassert>
#include <iostream>
using namespace processes_ui;
static bool apart(const Box& x,const Box& y){return x.x+x.w<=y.x||y.x+y.w<=x.x||x.y+x.h<=y.y||y.y+y.h<=x.y;}
static bool inside(const Box& a,const Box& b){return a.x>=b.x&&a.y>=b.y&&a.x+a.w<=b.x+b.w&&a.y+a.h<=b.y+b.h;}
int main(){
 for(int w=624;w<=1920;w+=17)for(int h=360;h<=1100;h+=20)for(int state=0;state<16;++state){
  Fit fit;fit.find=state&1;fit.details=(state&2)!=0;fit.chosen=(state&4)!=0;fit.findings=(state&8)!=0;
  const auto s=surface(w,h,fit);const auto& g=s.boxes;
  for(std::size_t a=0;a<g.size();++a)if(g[a].shown){
   assert(g[a].x>=0&&g[a].y>=0&&g[a].x+g[a].w<=w&&g[a].y+g[a].h<=h);
   for(std::size_t b=a+1;b<g.size();++b)assert(!g[b].shown||apart(g[a],g[b]));
  }
  for(auto id:{Filter,FindScope,SaveReport,Options,Notice,Status,TabCpu,TabNetwork})assert(g[id].shown);
  assert(g[Filter].w>=180&&g[Status].w>=160&&g[FindRun].shown==(fit.find||(s.tight&&fit.details)));
  /* The list is there unless a low, narrow window shows the details in its place. */
  assert(g[Entries].shown!=(s.tight&&fit.details)&&(!g[Entries].shown||(g[Entries].h>=64&&inside(g[Entries],s.listCard))));
  assert(g[Details].shown==fit.details&&(!fit.details||(g[Details].h>=64&&g[PaneCombo].shown&&g[Copy].shown&&g[Reveal].shown)));
  assert(s.tight||g[End].shown==fit.chosen); /* a low, narrow window has the actions in the row menu */
  assert(s.tight||fit.details||g[Chart].shown);
  if(g[Chart].shown)assert(inside(g[Chart],s.railCard));
 }
 {const auto g=geometry(1180,780);assert(g[Chart].shown&&g[Chart].h>=200&&g[Selected].shown&&g[Chart].x>=g[Entries].x+g[Entries].w&&g[Entries].h>=360&&g[TabGpu].x<g[TabNetwork].x);}
 {Fit wide;wide.tabs={120,120,200,300,220};const auto g=geometry(640,700,wide);assert(g[AttentionCard].x+g[AttentionCard].w<=640-24);} /* long tab names shrink */
 for(int dpi:{96,120,144,192}){
  const auto px=[dpi](int dip){return (dip*dpi+48)/96;};
  for(int window:{640,900,920,1180,1280,1920})for(bool path:{false,true}){
   const int room=px(geometry(window-16,680)[Entries].w)-px(17)-2;
   const auto widths=processColumns(room,dpi,px(72),path);
   int used=0;for(auto width:widths){assert(width>=0);used+=width;}
   assert(used==room&&widths[NameColumn]>=px(72)&&(path||widths[NameColumn]>=px(160)));
   assert(widths[path?PublisherColumn:PathColumn]==0&&(!path||widths[PathColumn]>=px(60)));
   assert(widths[IoColumn]>=px(72)+2*px(columnPadding)&&widths[PidColumn]==px(66));
  }
 }
 std::cout<<"PASS Fixmere Monitor layouts at 624-1920 wide, 360-1100 high, with and without details, choice, findings and search; all controls bounded and apart\n";}
