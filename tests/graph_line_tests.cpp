// The shared graph: a line only where there was a reading, its dot, the soft fill, the dashes, and the card around it.
#include "../src/native_ui.hpp"
#include "../src/graph_line.hpp"
#include <cstdio>
int main(){
 int failures=0;const auto check=[&](bool ok,const char* what){if(!ok){std::printf("FAIL %s\n",what);++failures;}};
 HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);HBITMAP image=CreateCompatibleBitmap(screen,400,200);const auto old=SelectObject(dc,image);
 const auto clear=[&]{const RECT all{0,0,400,200};FillRect(dc,&all,static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));};
 const auto inked=[&](RECT r){int n=0;for(int y=r.top;y<r.bottom;++y)for(int x=r.left;x<r.right;++x)n+=GetPixel(dc,x,y)!=RGB(255,255,255);return n;};
 for(const bool contrast:{false,true}){
  ui::highContrast=contrast;const COLORREF colour=graph::colour(graph::Metric::Cpu);
  graph::Trace trace;for(int x=20;x<=140;x+=20)trace.add(x,60);trace.gap();for(int x=240;x<=360;x+=20)trace.add(x,60);
  clear();graph::line(dc,150,trace,{colour});
  check(inked({40,55,120,65})>0&&inked({260,55,340,65})>0,"both runs are drawn");
  check(inked({150,0,230,200})==0,"nothing is drawn where there was no reading");
  check(GetPixel(dc,360,60)==colour,"the dot sits on the current value");
  check((inked({40,80,120,140})>0)!=contrast,"the area under the line is filled, except in high contrast");
  if(!contrast)check(GetRValue(GetPixel(dc,80,66))<GetRValue(GetPixel(dc,80,140)),"the fill fades towards the base");
  clear();graph::line(dc,150,trace,{colour,graph::Dash::Solid,false,false});
  check(inked({362,50,380,70})==0,"no dot when the last point is not the current value");
  const auto gaps=[&](graph::Dash dash){clear();graph::sample(dc,20,60,200,colour,dash);int n=0;for(int x=22;x<218;++x)n+=inked({x,57,x+1,64})==0;return n;};
  const int solid=gaps(graph::Dash::Solid),dashed=gaps(graph::Dash::Dashed),dotted=gaps(graph::Dash::Dotted);
  check(solid==0&&dashed>0&&dotted>0,"dashed and dotted lines have gaps, a solid one has none");
  clear();graph::Trace one;one.add(100,60);graph::line(dc,150,one,{colour});check(inked({90,50,110,70})>0,"a single reading is visible");
  clear();graph::line(dc,150,{},{colour});check(inked({0,0,400,200})==0,"no readings draw nothing");
  graph::Card card;card.name=L"CPU";card.value=L"14%";card.sub=L"20 threads";card.colour=colour;
  RECT box{0,0,ui::d(180),ui::d(84)};clear();const RECT plot=graph::card(dc,box,card);
  check(plot.left>box.left&&plot.right<box.right&&plot.top>ui::d(40)&&plot.bottom<box.bottom&&plot.bottom-plot.top>=ui::d(14),"the plot lies inside the card, under the words");
  const RECT low=graph::card(dc,RECT{0,0,ui::d(180),ui::d(34)},card);check(low.right<=low.left,"a very low card has no line");
 }
 ui::highContrast=false;
 for(int i=0;i<static_cast<int>(graph::Metric::Count);++i)for(int k=0;k<i;++k)check(graph::colour(static_cast<graph::Metric>(i))!=graph::colour(static_cast<graph::Metric>(k)),"each metric has its own colour");
 SelectObject(dc,old);DeleteObject(image);DeleteDC(dc);ReleaseDC(nullptr,screen);
 std::printf(failures?"%d graph checks failed\n":"Graph checks passed\n",failures);return failures?1:0;
}
