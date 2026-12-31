#pragma once
// The live test view: a tile per processor or memory block, or a map per disk, over the rate of the last 45 seconds.
// During Burn-in it also shows the temperatures and the power that were read: per processor on its tile, and a card for each.
// Include after native_ui.hpp. Paint only, from what the workers reported (wdiag_live.hpp).
#include "wdiag_live.hpp"
#include "graph_line.hpp"
#include "fixmere_sensors_core.hpp"
#include <string>
#include <vector>
namespace wdiag_view {
namespace wl=wdiag_live;
constexpr int Height=212,Samples=90,TileSamples=24;
inline std::wstring grouped(uint64_t value){
 std::wstring text=std::to_wstring(value);
 for(int at=int(text.size())-3;at>0;at-=3)text.insert(size_t(at),L",");
 return text;}
// One brush per fill color for the lifetime of a paint pass.
struct FillBrushes {
 struct Entry {COLORREF color;HBRUSH brush;};
 std::vector<Entry> entries;
 FillBrushes(){entries.reserve(8);}
 FillBrushes(const FillBrushes&)=delete;
 FillBrushes& operator=(const FillBrushes&)=delete;
 ~FillBrushes(){for(auto& entry:entries)DeleteObject(entry.brush);}
 HBRUSH get(COLORREF color){
  for(const auto& entry:entries)if(entry.color==color)return entry.brush;
  entries.push_back({color,nullptr});
  return entries.back().brush=CreateSolidBrush(color);
 }
};
struct View {
 wl::Pulse pulse;
 ULONGLONG began=0,at=0;
 wl::Kind kind=wl::Kind::None;
 uint64_t before=0,last[wl::MaxLanes]{};
 double rate=0,trend[Samples]{};
 enum Reading {Processor,Graphics,Drives,Power,Readings};
 int read[Readings][Samples]{}; // C or W, 0 when not read
 float history[wl::MaxLanes][TileSamples]{};
 int samples=0;

 void reset(){*this=View{};}
 // Called twice a second by the window's timer.
 void sample(const wl::State& s,ULONGLONG now){
  const auto current=s.kind.load();if(current==wl::Kind::None)return;
  if(current!=kind){reset();kind=current;}
  pulse.sample(s,now);
  const bool next=began!=s.began.load(); // the rate line carries on from one test to the next
  if(next){began=s.began.load();at=began;before=0;for(auto& value:last)value=0;}
  if(now<at+100)return; // too short a step to give a rate
  const double seconds=double(now-at)/1000.0;
  const uint64_t total=current==wl::Kind::Cpu?s.checks.load():s.bytes.load();
  rate=total>=before?double(total-before)/seconds:0;before=total;at=now;samples=(std::min)(samples+1,Samples);
  for(int i=0;i+1<Samples;++i)trend[i]=trend[i+1];
  trend[Samples-1]=rate;const int latest[Readings]={s.cpu.load(),s.gpu.load(),s.drive.load(),s.watts.load()};
  for(int r=0;r<Readings;++r){for(int i=0;i+1<Samples;++i)read[r][i]=read[r][i+1];read[r][Samples-1]=(std::max)(0,latest[r]);}
  for(size_t lane=0,n=s.lanes.load();lane<n&&lane<wl::MaxLanes;++lane){
   const uint64_t ticks=s.ticks[lane].load();
   for(int i=0;i+1<TileSamples;++i)history[lane][i]=history[lane][i+1];
   history[lane][TileSamples-1]=ticks>=last[lane]?float(double(ticks-last[lane])/seconds):0.f;
   last[lane]=ticks;}}
 size_t count(const wl::State& s,wl::Lane state)const{
  size_t found=0;for(size_t i=0,n=s.lanes.load();i<n&&i<wl::MaxLanes;++i)found+=s.lane[i].load()==state;
  return found;}
 size_t stalled(const wl::State& s,ULONGLONG now)const{
  size_t found=0;for(size_t i=0,n=s.lanes.load();i<n&&i<wl::MaxLanes;++i)found+=pulse.stalled(s,i,now);
  return found;}
 std::wstring headline(const wl::State& s,ULONGLONG now,int& tone)const{
  tone=0;const size_t lanes=s.lanes.load();
  const auto what=s.kind.load();if(what==wl::Kind::None)return L"Preparing the next test";
  const wchar_t* unit=what==wl::Kind::Cpu?L"processor":what==wl::Kind::Memory?L"memory block":L"disk";
  const auto many=[&](size_t n){return std::to_wstring(n)+L" "+unit+(n==1?L"":L"s");};
  if(const size_t n=count(s,wl::Faulted)){tone=3;return L"Wrong result on "+many(n);}
  if(const size_t n=stalled(s,now)){tone=2;return L"No response from "+many(n)+L" for 5 seconds";}
  if(const size_t n=count(s,wl::NotLoaded)){tone=2;return many(n)+L" could not be loaded";}
  if(auto phase=s.phase.load())return phase;
  if(what==wl::Kind::Storage&&!s.bytes.load())return L"Waiting for "+many(lanes)+L": health data or the drive's own self-test";
  return (what==wl::Kind::Storage?L"Reading ":L"Testing ")+many(lanes);}
 // "CPU 56 °C  ·  GPU 48 °C  ·  drive 41 °C", for the readings there are.
 static std::wstring temperatures(const wl::State& s){std::wstring t;
  const struct {const wchar_t* name;int value;} all[]={{L"CPU ",s.cpu.load()},{L"GPU ",s.gpu.load()},{L"drive ",s.drive.load()}};
  for(auto& r:all)if(r.value>0)t+=(t.empty()?L"":L"  ·  ")+std::wstring(r.name)+std::to_wstring(r.value)+L" °C";
  return t;}
 static std::wstring memoryWork(const wl::State& s){
  const auto bytes=s.bytes.load();
  return s.kind.load()==wl::Kind::Cpu&&bytes?L"  \u00b7  memory "+grouped(bytes/1000000000)+L" GB":std::wstring();
 }
 std::wstring measured(const wl::State& s,bool includeMemory=true)const{
  const auto what=s.kind.load();if(what==wl::Kind::None)return L"";
  if(what==wl::Kind::Cpu){
   std::wstring line;
   const unsigned mhz=s.mhz.load();
   if(mhz){wchar_t clock[32];swprintf_s(clock,L"%.2f GHz  \u00b7  ",mhz/1000.0);line=clock;}
   const auto t=temperatures(s);
   if(!t.empty())line+=t+L"  \u00b7  ";
   line+=grouped(s.checks.load())+(t.empty()?L" results verified":L" verified");
   if(!mhz&&samples&&what==kind)line+=L"  \u00b7  "+grouped(uint64_t(rate))+L" a second";
   if(includeMemory)line+=memoryWork(s);
   return line;
  }
  if(!s.bytes.load())return L"";
  return grouped(s.bytes.load()/1000000)+L" MB"+(samples&&what==kind?L"  ·  "+grouped(uint64_t(rate/1e6))+L" MB/s":std::wstring());}
 std::wstring summary(const wl::State& s,ULONGLONG now)const{int tone=0;return headline(s,now,tone)+L". "+measured(s);}

 void paint(HDC dc,RECT area,const wl::State& s,ULONGLONG now)const{
  const COLORREF back=ui::tokenColor(ui::white,COLOR_WINDOW),strong=ui::tokenColor(ui::accent,COLOR_HIGHLIGHT),pale=ui::tokenColor(RGB(163,196,224),COLOR_HIGHLIGHT);
  FillBrushes brushes;
  const auto fill=[&](RECT r,COLORREF c){if(r.right>r.left&&r.bottom>r.top)FillRect(dc,&r,brushes.get(c));};
  const auto write=[&](const std::wstring& t,RECT r,HFONT font,COLORREF c,UINT align){
   auto old=SelectObject(dc,font);SetTextColor(dc,c);
   DrawTextW(dc,t.c_str(),-1,&r,align|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(dc,old);};
  COLORREF goodTint,good,warnTint,warn,badTint,bad,unused,headColor;
  const auto style=ui::progressStyle();
  progress_card::tone(style,progress_card::Good,goodTint,good);
  progress_card::tone(style,progress_card::Warn,warnTint,warn);
  progress_card::tone(style,progress_card::Bad,badTint,bad);
  fill(area,back);SetBkMode(dc,TRANSPARENT);

  int tone=0;const auto head=headline(s,now,tone);progress_card::tone(style,tone,unused,headColor);
  const RECT top{area.left,area.top,area.right,area.top+ui::d(22)};RECT left=top,right=top;
  left.right=right.left=(area.left+area.right)/2;
  write(head,left,ui::strong,tone?headColor:ui::ink,DT_LEFT);
  const auto memory=memoryWork(s);
  if(!memory.empty()){
   auto old=SelectObject(dc,ui::captionFont);SIZE size{};
   GetTextExtentPoint32W(dc,memory.c_str(),int(memory.size()),&size);SelectObject(dc,old);
   RECT field=right;field.left=(std::max)(right.left,right.right-size.cx);right.right=field.left;
   write(memory,field,ui::captionFont,ui::muted,DT_RIGHT);
  }
  write(measured(s,false),right,ui::captionFont,ui::muted,DT_RIGHT);

  const auto what=s.kind.load();const int count=int((std::min)(s.lanes.load(),wl::MaxLanes));
  RECT body{area.left,top.bottom+ui::d(8),area.right,area.bottom-ui::d(92)};
  cards(dc,RECT{area.left,area.bottom-ui::d(84),area.right,area.bottom},s,what);
  if(count&&what==wl::Kind::Storage){
   const int disks=(std::min)(count,4),cells=int(wl::MapCells)/count,label=ui::d(48);
   const int height=(body.bottom-body.top)/disks;
   for(int disk=0;disk<disks&&cells;++disk){
    const RECT row{body.left,body.top+disk*height,body.right,(std::min)(body.top+(disk+1)*height-ui::d(6),body.top+disk*height+ui::d(36))};
    RECT name=row;name.right=row.left+label;write(L"Disk "+std::to_wstring(disk+1),name,ui::captionFont,ui::muted,DT_LEFT);
    for(int i=0;i<cells;++i){
     const int width=row.right-row.left-label;RECT cell{row.left+label+MulDiv(width,i,cells),row.top,row.left+label+MulDiv(width,i+1,cells),row.bottom};
     if(cells<=64)cell.right-=ui::d(2);
     const int state=s.map[disk*cells+i].load();
     fill(cell,state==wl::Bad?bad:state==wl::Read?strong:ui::tintFill());}}
  }else if(count&&what!=wl::Kind::None){
   const int columns=(std::min)(count,(std::max)(8,(count+3)/4)),rows=(count+columns-1)/columns,gap=ui::d(count>64?2:5);
   const int width=body.right-body.left+gap,height=(body.bottom-body.top+gap)/rows;
   float most=0;for(int lane=0;lane<count;++lane)for(float value:history[lane])most=(std::max)(most,value);
   for(int lane=0;lane<count;++lane){
    const int x=lane%columns,y=lane/columns;
    RECT tile{body.left+MulDiv(width,x,columns),body.top+y*height,body.left+MulDiv(width,x+1,columns)-gap,body.top+(y+1)*height-gap};
    const int state=s.lane[lane].load();const bool stuck=pulse.stalled(s,size_t(lane),now);
    const COLORREF tint=state==wl::Faulted?badTint:state==wl::NotLoaded?ui::tintFill():stuck?warnTint:ui::tintAccent();
    const COLORREF edge=state==wl::Faulted?bad:stuck?warn:ui::highContrast?ui::ink:CLR_NONE;
    ui::roundRect(dc,tile,ui::d(4),tint,edge);
    RECT chart=tile;InflateRect(&chart,-ui::d(3),-ui::d(3));
    const bool labelled=tile.right-tile.left>=ui::d(24)&&tile.bottom-tile.top>=ui::d(26);
    if(labelled)chart.top+=ui::d(14);
    if(what==wl::Kind::Memory){
     const int position=state==wl::Finished?2000:int(s.position[lane].load()),wide=chart.right-chart.left;
     RECT written=chart,checked=chart;
     written.right=chart.left+MulDiv(wide,(std::min)(position,1000),1000);
     checked.right=chart.left+MulDiv(wide,(std::max)(position-1000,0),1000);
     fill(written,pale);fill(checked,state==wl::Faulted?bad:strong);
    }else if(state!=wl::NotLoaded&&what==kind&&most>0){
     for(int i=0;i<TileSamples;++i){
      RECT bar=chart;bar.left=chart.left+MulDiv(chart.right-chart.left,i,TileSamples);bar.right=chart.left+MulDiv(chart.right-chart.left,i+1,TileSamples);
      bar.top=chart.bottom-LONG(history[lane][i]/most*float(chart.bottom-chart.top));
      fill(bar,state==wl::Faulted?bad:stuck?warn:i+1==TileSamples?strong:pale);}}
    if(labelled){
     RECT number{tile.left+ui::d(4),tile.top+ui::d(1),tile.right-ui::d(3),tile.top+ui::d(17)};
     const int c=what==wl::Kind::Cpu?s.heat[lane].load():0;
     write(state==wl::NotLoaded?L"Off":std::to_wstring(lane)+(c>0&&tile.right-tile.left>=ui::d(56)?L"  ·  "+std::to_wstring(c)+L"°":L""),number,ui::captionFont,ui::muted,DT_LEFT);}}}

 }
 // A card for the work done each second, and one for each reading Burn-in has: each on its own scale.
 void cards(HDC dc,RECT area,const wl::State& s,wl::Kind what)const{
  using graph::Metric;struct Item {graph::Card card;int reading;double low,high;};std::vector<Item> all;
  double most=0;for(double value:trend)most=(std::max)(most,value);
  const bool work=samples&&what==kind&&most>0;
  const auto amount=[&](double value){return what==wl::Kind::Cpu?grouped(uint64_t(value))+L"/s":grouped(uint64_t(value/1e6))+L" MB/s";};
  {graph::Card c;c.name=what==wl::Kind::Memory?L"Memory":what==wl::Kind::Storage?L"Disk":L"CPU checks";c.shortName=what==wl::Kind::Storage?L"Disk":what==wl::Kind::Memory?L"RAM":L"Checks";
   c.colour=graph::colour(what==wl::Kind::Memory?Metric::Memory:what==wl::Kind::Storage?Metric::Disk:Metric::Cpu);
   c.value=work?amount(rate):L"\u2014";c.sub=work?L"Peak "+amount(most):L"Waiting";all.push_back({c,-1,0,most*1.15});}
  const auto add=[&](int reading,int now,const wchar_t* name,const wchar_t* brief,Metric metric,const wchar_t* unit,fixmere_sensors::Limit limit={}){
   int peak=now;for(int value:read[reading])peak=(std::max)(peak,value);
   if(peak<=0)return;
   graph::Card c;c.name=name;c.shortName=brief;c.colour=graph::colour(metric);c.value=now>0?std::to_wstring(now)+unit:L"\u2014";c.sub=now>0?L"Highest "+std::to_wstring(peak)+unit:L"No answer";
   if(const int level=now>0?fixmere_sensors::level(limit,now):0){c.level=level;c.sub=L"Over "+std::to_wstring(int(level==3?limit.hot:limit.warn))+unit;}
   all.push_back({c,reading,metric==Metric::Temperature?20.0:0.0,metric==Metric::Temperature?110.0:peak*1.15});};
  add(Processor,s.cpu.load(),L"CPU temperature",L"CPU",Metric::Temperature,L" \u00b0C",fixmere_sensors::cpuLimit(0));
  add(Graphics,s.gpu.load(),L"GPU temperature",L"GPU",Metric::Temperature,L" \u00b0C",fixmere_sensors::GpuTemperature);
  add(Drives,s.drive.load(),L"Drive temperature",L"Drive",Metric::Temperature,L" \u00b0C",s.driveNvme.load()?fixmere_sensors::NvmeTemperature:fixmere_sensors::AtaTemperature);
  add(Power,s.watts.load(),L"CPU power",L"Power",Metric::Power,L" W");
  const int gap=ui::d(8),count=int(all.size()),width=(area.right-area.left+gap)/count;
  for(int i=0;i<count;++i){
   const auto& item=all[size_t(i)];const LONG left=area.left+i*width;
   const RECT plot=graph::card(dc,RECT{left,area.top,i+1==count?area.right:left+width-gap,area.bottom},item.card);
   if(!samples||what!=kind||(item.reading<0&&!work))continue;
   graph::Trace trace;
   for(int k=Samples-samples;k<Samples;++k){
    const double value=item.reading<0?trend[k]:double(read[item.reading][k]);
    if(item.reading>=0&&value<=0){trace.gap();continue;}
    trace.add(plot.left+double(plot.right-plot.left)*k/(Samples-1),plot.bottom-(std::clamp)((value-item.low)/(item.high-item.low),0.0,1.0)*(plot.bottom-plot.top));}
   graph::line(dc,plot.bottom,trace,{item.card.colour,graph::Dash::Solid,true,item.reading<0||read[item.reading][Samples-1]>0});}
 }
};
}
