// Fixmere Sensors: live temperatures, clocks, load, power and battery figures with min / max / average, the last minute as a
// trend line, a CSV log and a plain-text report. It reads what Windows exposes, plus the processor's
// own sensors through PawnIO when the technician agrees to install it (as in WDIAG). With PawnIO in use it also reads
// the motherboard's sensor chip (temperatures and fans) and DDR5 module temperatures; board voltages are not shown.
// Nothing is changed on the hardware: see fixmere_sensors_board.hpp for the few selection writes those chips need.
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "fixmere_sensors_sources.hpp"
#include "native_ui.hpp"
#include "stay_awake.hpp"
#include "graph_line.hpp"
#include "ui_choice.hpp"
#include "grouped_list.hpp"
#include "portable_settings.hpp"
#include "fixmere_local.hpp"
#include "tool_links.hpp"
#include "bench_log.hpp"
#include "pe_keyboard.hpp"
#include "atomic_text_save.hpp"
#include <array>
#include <atomic>
#include <iterator>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
using namespace fixmere_sensors;
enum {idHeading=10,idSubtitle,idPause,idReset,idSummary,idBanner,idPawn,idListTitle,idList,idSave,idLog,idStatus,idClose,idTimeline,idLogInterval,idPreset,idDevice=40,idChip=50};
enum Column {SensorColumn,NowColumn,MinColumn,MaxColumn,AverageColumn,TrendColumn,Columns};
constexpr ULONGLONG CsvIntervals[]={1000,5000,15000,60000};
constexpr UINT TickReady=WM_APP+1,PawnDone=WM_APP+2;
const wchar_t* const Subtitle=L"Live temperatures, clocks, load, power and battery wear.";

using Row=ViewRow; // Header and Cores: index into the board's groups; Sensor: into its rows; Core: its load, clock and temperature
struct App {
 HWND timeline=nullptr,logInterval=nullptr;
 std::array<HWND,TimelineSeries> chips{};std::vector<SeriesKey> picked;Preset preset=Preset::Overview;HWND graphMenu=nullptr;std::wstring drive;bool presetChecked=false; // the timeline's series, oldest first
#ifdef FIXMERE_SENSORS_PREVIEW
 bool storagePreview=false,csvPreview=false,threeSeries=false,pinHover=false;
#endif
 std::array<HWND,6> devices{};int device=0,timelineX=-1;
 std::vector<unsigned char> coreClasses; // per physical core, for the P and E labels
 HWND window=nullptr,heading=nullptr,subtitle=nullptr,pause=nullptr,reset=nullptr,summary=nullptr,banner=nullptr,pawn=nullptr,listTitle=nullptr,list=nullptr,save=nullptr,log=nullptr,status=nullptr,close=nullptr;
 HIMAGELIST rows=nullptr;bool preview=false,reduced=false,paused=false,pawnReady=false,installing=false;
 std::set<std::wstring> coresOpen,folded;int hot=-1; // devices whose per-core rows are unfolded; the row under the pointer
 Board board;std::vector<Row> view;std::vector<std::wstring> missing;ULONGLONG since=0;
 // Shared with the worker.
 std::mutex lock;std::condition_variable wake;std::vector<Reading> tick;std::vector<std::wstring> tickMissing;bool tickReady=false,tickPawn=false;
 std::thread worker;std::atomic<bool> stop{false},hold{false},wantPawn{false},retryPawn{false};std::wstring pawnFolder;
 // The install thread publishes its result before notifying the window. Shutdown joins it before cleanup.
 std::thread installer;std::atomic<bool> installDone{false};bool installOk=false;std::wstring installWhy;
 Log csv;HANDLE csvFile=INVALID_HANDLE_VALUE;std::wstring csvPath;std::size_t csvLines=0;ULONGLONG csvInterval=1000,csvNext=0;
 std::wstring message;ULONGLONG messageUntil=0;
} app;

COLORREF strongTone(int level){COLORREF tint,strong;ui::tone(level,tint,strong);return strong;}
// The shared graph colour of a reading. A line keeps it past a limit: words say that.
graph::Metric metric(const Series& s){
 switch(family(s)){
  case Family::Temperature:return graph::Metric::Temperature;case Family::Power:case Family::Battery:return graph::Metric::Power;
  case Family::Memory:return graph::Metric::Memory;case Family::Storage:return graph::Metric::Disk;
  default:return s.group.rfind(L"GPU",0)==0?graph::Metric::Gpu:graph::Metric::Cpu;
 }
}
COLORREF lineColour(const Series& s){return s.fresh?graph::colour(metric(s)):ui::muted;}
// The timeline's colours: the reading's own, or its device's or a free one when an earlier line has that already.
std::array<graph::Metric,TimelineSeries> timelineMetrics(){
 using graph::Metric;std::array<Metric,TimelineSeries> out{};std::vector<Metric> used;
 for(std::size_t i=0;i<app.picked.size()&&i<out.size();++i){
  const auto* s=app.board.find(app.picked[i].first,app.picked[i].second);const auto& group=app.picked[i].first;
  const Metric device=group.rfind(L"GPU",0)==0?Metric::Gpu:group.rfind(L"Drive",0)==0?Metric::Disk:group.rfind(L"Battery",0)==0?Metric::Power:Metric::Cpu;
  for(const auto m:{s?metric(*s):device,device,Metric::Network,Metric::Memory,Metric::Gpu})if(std::find(used.begin(),used.end(),m)==used.end()){out[i]=m;break;}
  used.push_back(out[i]);
 }
 return out;
}
COLORREF timelineColour(std::size_t slot,const Series& s){return s.fresh?graph::colour(timelineMetrics()[slot]):ui::muted;}
void words(HDC dc,const std::wstring& value,RECT r,HFONT font,COLORREF colour,UINT align){auto old=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,colour);DrawTextW(dc,value.c_str(),-1,&r,align|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);}
void setLabel(HWND w,const std::wstring& value){wchar_t current[512]{};GetWindowTextW(w,current,512);if(value!=current)SetWindowTextW(w,value.c_str());}
std::wstring clockNow(){SYSTEMTIME t{};GetLocalTime(&t);wchar_t b[32];swprintf_s(b,L"%04u-%02u-%02u %02u:%02u:%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);return b;}
std::wstring stampName(){std::wstring s=bench_log::now();for(auto& ch:s)if(ch==L':'||ch==L' ')ch=L'-';return s;}
std::wstring computerName(){wchar_t c[MAX_COMPUTERNAME_LENGTH+1]{};DWORD n=MAX_COMPUTERNAME_LENGTH+1;GetComputerNameW(c,&n);return c;}
void say(const std::wstring& text,ULONGLONG ms=8000){app.message=text;app.messageUntil=GetTickCount64()+ms;}

// PawnIO ships with WDIAG in Apps\Legacy\X64\PawnIO; Fixmere Sensors runs from Apps\Support\<arch>. A copy beside Fixmere Sensors wins.
std::wstring findPawnFolder(){
 const auto here=pawnio::folder();if(here.size()<7||pawnio::shipped(here))return here;
 const auto legacy=here.substr(0,here.size()-7)+L"..\\..\\Legacy\\X64\\PawnIO\\";wchar_t full[MAX_PATH*2]{};
 const DWORD n=GetFullPathNameW(legacy.c_str(),static_cast<DWORD>(std::size(full)),full,nullptr);return n&&n<std::size(full)&&pawnio::shipped(full)?std::wstring(full):here;}
bool canInstallPawn(){
#ifdef _WIN64
 static const bool elevated=ui::elevated();
 return !app.preview&&!app.reduced&&!app.pawnReady&&!app.installing&&elevated&&!pawnio::present()&&pawnio::shipped(app.pawnFolder);
#else
 return false;
#endif
}

// ---- worker: one tick a second ----
void work(HWND target){
 Sources s(app.reduced);s.pawnFolder=app.pawnFolder;s.wantPawn=app.wantPawn;
 while(!app.stop){
  if(app.retryPawn.exchange(false)){s.wantPawn=app.wantPawn;s.retryPawn();}
  if(!app.hold){auto readings=s.tick();auto missing=s.missing();
   {std::lock_guard<std::mutex> g(app.lock);app.tick=std::move(readings);app.tickMissing=std::move(missing);app.tickPawn=s.pawnReady();app.tickReady=true;}
   PostMessageW(target,TickReady,0,0);}
  std::unique_lock<std::mutex> g(app.lock);app.wake.wait_for(g,std::chrono::seconds(1),[]{return app.stop.load()||app.retryPawn.load();});
 }
}
void stopWorker(){if(!app.worker.joinable())return;{std::lock_guard<std::mutex> g(app.lock);app.stop=true;}app.wake.notify_all();app.worker.join();}

#ifdef FIXMERE_SENSORS_PREVIEW
void storageSample(int i){
 const std::wstring drive=L"Drive 0 · SanDisk 512 GB";
 app.board.update({{drive,L"Temperature",Kind::Temperature,25,{}},{drive,L"Life used",Kind::Percent,1,{}},
  {drive,L"Spare blocks left",Kind::Percent,100,{}},{drive,L"Powered on",Kind::Hours,176,{}},
  {drive,L"Read activity",Kind::Throughput,0,{}},{drive,L"Write activity",Kind::Throughput,400000,{}}},i*5.0,L"15:21");
}
#endif
// ---- list model ----
const wchar_t* emptyListText(){
 if(app.board.rows().empty())return L"Reading sensors…";
 static constexpr const wchar_t* texts[]={L"No processor sensors could be read.",L"No graphics sensors could be read.",L"No drive sensors could be read.",
  L"No battery was found.",L"No other sensors could be read.",L"Nothing has happened in this session yet."};
 return texts[app.device];
}
void rebuildView(){
 std::vector<Row> v;
 static constexpr const wchar_t* prefixes[]={L"CPU",L"GPU",L"Drive",L"Battery"};
 if(app.coresOpen.count(L"*"))for(const auto& g:app.board.groups())app.coresOpen.insert(g);
 if(app.device==5){for(std::size_t i=0;i<app.board.events().size();++i)v.push_back({RowType::Sensor,i});}
 else v=viewRows(app.board,[](const std::wstring& group){
  const auto matches=[&](int device){return group.rfind(prefixes[device],0)==0;};
  return app.device<4?matches(app.device):!(matches(0)||matches(1)||matches(2)||matches(3));},app.coresOpen,app.folded);
 const bool grew=v.size()!=app.view.size();app.view=std::move(v);if(app.view.empty())grouped::refreshEmpty(app.list);
 if(grew)ListView_SetItemCountEx(app.list,static_cast<int>(app.view.size()),LVSICF_NOSCROLL|LVSICF_NOINVALIDATEALL);
 InvalidateRect(app.list,nullptr,FALSE);
}
// A device header's key figure: its hottest temperature, else its load, else its charge.
const Series* headerKey(std::size_t group){
 const auto& name=app.board.groups()[group];const Series* best=nullptr;
 for(const auto& s:app.board.rows())if(s.fresh&&s.group==name&&s.kind==Kind::Temperature&&(!best||s.last>best->last))best=&s;
 if(best)return best;
 for(const wchar_t* wanted:{L"Load (total)",L"Load",L"Charge"})if(const auto* s=app.board.find(name,wanted);s&&s->fresh)return s;
 return nullptr;
}
int groupLevel(std::size_t group,bool& fresh){
 int worst=0;fresh=false;
 for(const auto& s:app.board.rows())if(s.group==app.board.groups()[group]&&s.fresh){fresh=true;worst=std::max(worst,s.level());}
 return worst;
}
// "1038 MHz · 54 °C": the clock and temperature beside a core's load.
std::wstring coreExtras(const Row& r){
 std::wstring out;const auto& rows=app.board.rows();
 for(auto i:{r.clock,r.temperature}){
  if(i>=rows.size()||&rows[i]==primary(app.board,r)||!rows[i].fresh)continue;
  out+=(out.empty()?L"":L"  \x00B7  ")+format(rows[i].kind,rows[i].last);
 }
 return out;
}
// "Core 3 · P" on a hybrid processor, else "Core 3".
std::wstring coreName(const Row& r){const auto type=coreType(app.coreClasses,r.core);return L"Core "+std::to_wstring(r.core)+(type.empty()?L"":L" \x00B7 "+type);}
std::wstring sensorLabel(const Series& s){
 if(s.name==L"Life used")return L"Life used · lower is better";
 if(s.name==L"Spare blocks left")return L"Spare blocks left · higher is better";
 return s.name;
}
std::wstring cell(const Row& r,int col){
 if(app.device==5){const auto& e=app.board.events()[app.board.events().size()-1-r.index];return col==SensorColumn?e.time+L"  ·  "+e.description:L"";}
 if(r.type==RowType::Header){
  if(col!=SensorColumn)return L"";
  const auto* key=headerKey(r.index);
  return app.board.groups()[r.index]+(key?std::wstring(key->kind==Kind::Temperature?L"  ·  Temperature  ":L"  ·  ")+format(key->kind,key->last):L"")+(app.folded.count(app.board.groups()[r.index])?L"  (folded)":L"");
 }
 if(r.type==RowType::Cores)return col==SensorColumn?L"Cores ("+std::to_wstring(r.cores)+L")":L"";
 const auto* found=primary(app.board,r);if(!found)return L"";
 const auto& s=*found;
 if(r.type==RowType::Core&&col==SensorColumn){const auto extras=coreExtras(r);return coreName(r)+(extras.empty()?L"":L"  \x00B7  "+extras);}
 if(s.kind==Kind::Flag&&col>=MinColumn)return col==TrendColumn?flagHistory(s):L"";
 const std::wstring word=s.fresh?statusWord(s):L"";
 switch(col){case SensorColumn:return word.empty()?sensorLabel(s):sensorLabel(s)+L"  \x00B7  "+word;case NowColumn:return s.fresh?format(s.kind,s.last):L"—";case MinColumn:return format(s.kind,s.low);case MaxColumn:return format(s.kind,s.high);
  case AverageColumn:return s.count?format(s.kind,s.average()):L"—";default:return L"";}
}
// Widens lo..hi to cover a series' history and live value.
void widen(const Series& s,double& lo,double& hi){
 for(const auto& point:s.history){lo=std::min(lo,point.value);hi=std::max(hi,point.value);}
 if(s.fresh){lo=std::min(lo,s.last);hi=std::max(hi,s.last);}
}
void drawTrend(HDC dc,RECT plot,const Series& s,double span,double lo,double hi,const graph::Style& style){
 if(s.history.empty()||span<=0.0||plot.right<=plot.left||plot.bottom<=plot.top)return;
 if(hi-lo<1e-9){lo-=1;hi+=1;}
 graph::Trace trace;
 const auto add=[&](double at,double value,bool gap){if(gap)trace.gap();trace.add(plot.left+(plot.right-plot.left)*at/span,plot.bottom-(plot.bottom-plot.top)*(value-lo)/(hi-lo));};
 for(const auto& p:s.history)add(p.at,p.value,p.gap);
 if(s.fresh)add(span,s.last,s.missed);
 graph::line(dc,plot.bottom,trace,style);
}
// A sparkline on its own scale.
void drawTrend(HDC dc,RECT plot,const Series& s,double span,bool fill,float dot){
 if(s.history.empty())return;
 double lo=s.history.front().value,hi=lo;widen(s,lo,hi);drawTrend(dc,plot,s,span,lo,hi,{lineColour(s),graph::Dash::Solid,fill,s.fresh,dot});
}
// A right-aligned figure with its unit in the lighter tone ("1038" ink, "MHz" muted), so the numbers line up.
void figure(HDC dc,const std::wstring& value,RECT t,HFONT font,COLORREF colour,Kind kind){
 const auto space=value.rfind(L' ');
 if(space==std::wstring::npos||kind==Kind::Duration||kind==Kind::Flag){words(dc,value,t,font,colour,DT_RIGHT|DT_VCENTER);return;}
 const auto unitText=value.substr(space+1);
 auto old=SelectObject(dc,ui::captionFont);SIZE size{};GetTextExtentPoint32W(dc,unitText.c_str(),static_cast<int>(unitText.size()),&size);SelectObject(dc,old);
 words(dc,unitText,RECT{t.right-size.cx,t.top,t.right,t.bottom},ui::captionFont,ui::muted,DT_RIGHT|DT_VCENTER);
 words(dc,value.substr(0,space),RECT{t.left,t.top,t.right-size.cx-ui::d(4),t.bottom},font,colour,DT_RIGHT|DT_VCENTER);
}
void hairlineAt(HDC dc,RECT b){HBRUSH line=CreateSolidBrush(RGB(206,218,228));RECT r{b.left,b.bottom-ui::d(1),b.right,b.bottom};FillRect(dc,&r,line);DeleteObject(line);}
void chevron(HDC dc,int x,int y,bool open,COLORREF colour){
 const int h=ui::d(3);HPEN pen=CreatePen(PS_SOLID,std::max(1,ui::d(1)),colour);auto old=SelectObject(dc,pen);
 const POINT right[]={{x-h/2,y-h},{x+h/2,y},{x-h/2,y+h+1}},down[]={{x-h,y-h/2},{x,y+h/2},{x+h+1,y-h/2-1}};
 Polyline(dc,open?down:right,3);SelectObject(dc,old);DeleteObject(pen);
}
LRESULT drawRow(NMLVCUSTOMDRAW* c){
 if(c->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW;
 const auto row=static_cast<std::size_t>(c->nmcd.dwItemSpec);if(row>=app.view.size())return CDRF_DODEFAULT;const auto& r=app.view[row];HDC dc=c->nmcd.hdc;
 if(ui::highContrast&&(app.device==5||r.type!=RowType::Header))return CDRF_DODEFAULT;
 const bool sel=ListView_GetItemState(app.list,static_cast<int>(row),LVIS_SELECTED)!=0,hover=static_cast<int>(row)==app.hot;
 const COLORREF ground=sel?ui::tintAccent():hover?ui::ground:ui::white;
 if(c->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){
  if(app.device==5||(r.type!=RowType::Header&&r.type!=RowType::Cores))return CDRF_NOTIFYSUBITEMDRAW;
  RECT b{};ListView_GetItemRect(app.list,static_cast<int>(row),&b,LVIR_BOUNDS);
  RECT now{};ListView_GetSubItemRect(app.list,static_cast<int>(row),NowColumn,LVIR_BOUNDS,&now);
  if(r.type==RowType::Header){
   // The device's section card: a status dot, the name, and one key figure lined up with the Now column.
   HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&b,back);DeleteObject(back);
   RECT card{b.left+ui::d(2),b.top+ui::d(2),b.right-ui::d(2),b.bottom-ui::d(1)};ui::roundRect(dc,card,ui::d(6),ui::tintSoft(),ui::hairline());
   bool fresh=false;const int level=groupLevel(r.index,fresh);const int cy=(b.top+b.bottom)/2,dot=ui::d(4);
   ui::roundRect(dc,{b.left+ui::d(12)-dot,cy-dot,b.left+ui::d(12)+dot,cy+dot},dot,fresh?strongTone(level>=2?level:1):ui::muted,CLR_NONE);
   words(dc,app.board.groups()[r.index],RECT{b.left+ui::d(24),b.top,now.left-ui::d(8),b.bottom},ui::strong,ui::ink,DT_LEFT|DT_VCENTER);
   const bool shut=app.folded.count(app.board.groups()[r.index])!=0;
   chevron(dc,b.right-ui::d(20),cy,!shut,ui::muted);
   if(shut)words(dc,L"Folded",RECT{now.right+ui::d(8),b.top,b.right-ui::d(32),b.bottom},ui::captionFont,ui::muted,DT_RIGHT|DT_VCENTER);
   if(const auto* key=headerKey(r.index);key&&key->kind==Kind::Temperature)
    words(dc,L"Temperature   "+format(key->kind,key->last),RECT{now.left,b.top,b.right-ui::d(88),b.bottom},ui::strong,key->level()>=2?strongTone(key->level()):ui::ink,DT_LEFT|DT_VCENTER);
   else if(key)figure(dc,format(key->kind,key->last),RECT{now.left+ui::d(8),b.top,now.right-ui::d(8),b.bottom},ui::strong,key->level()>=2?strongTone(key->level()):ui::ink,key->kind);
  }else{
   HBRUSH back=CreateSolidBrush(ground);FillRect(dc,&b,back);DeleteObject(back);
   const bool open=app.coresOpen.count(app.board.groups()[r.index])!=0;
   chevron(dc,b.left+ui::d(24),(b.top+b.bottom)/2,open,ui::muted);
   words(dc,L"Cores ("+std::to_wstring(r.cores)+L")",RECT{b.left+ui::d(36),b.top,now.left,b.bottom},ui::body,ui::ink,DT_LEFT|DT_VCENTER);
   words(dc,open?L"Load, clock and temperature per core":L"Select to show each core",RECT{now.right+ui::d(8),b.top,b.right-ui::d(8),b.bottom},ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
   hairlineAt(dc,b);
  }
  return CDRF_SKIPDEFAULT;}
 if(c->nmcd.dwDrawStage!=(CDDS_ITEMPREPAINT|CDDS_SUBITEM))return CDRF_DODEFAULT;
 const int col=c->iSubItem;
 RECT b{};if(!ListView_GetSubItemRect(app.list,static_cast<int>(row),col,LVIR_BOUNDS,&b))return CDRF_DODEFAULT;if(col==0)b.right=b.left+ListView_GetColumnWidth(app.list,0);
 HBRUSH back=CreateSolidBrush(ground);FillRect(dc,&b,back);DeleteObject(back);hairlineAt(dc,b);
 RECT t=b;t.left+=ui::d(col==0?(r.type==RowType::Core?36:20):8);t.right-=ui::d(8);
 if(app.device==5){words(dc,cell(r,col),t,ui::body,ui::ink,DT_LEFT|DT_VCENTER);return CDRF_SKIPDEFAULT;}
 const auto* found=primary(app.board,r);if(!found)return CDRF_SKIPDEFAULT;
 const auto& s=*found;const int level=s.level();
 if(col==SensorColumn&&r.type==RowType::Core){
  words(dc,coreName(r),t,ui::body,s.fresh?ui::ink:ui::muted,DT_LEFT|DT_VCENTER);
  words(dc,coreExtras(r),RECT{t.left+ui::d(84),t.top,t.right,t.bottom},ui::captionFont,ui::muted,DT_RIGHT|DT_VCENTER);
  return CDRF_SKIPDEFAULT;
 }
 if(col==TrendColumn){
  if(s.kind==Kind::Flag)words(dc,cell(r,col),t,ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
  else{InflateRect(&t,-ui::d(3),-ui::d(6));drawTrend(dc,t,s,app.board.elapsed(),false,2.f);}
  return CDRF_SKIPDEFAULT;
 }
 if(col==NowColumn){
  if(s.fresh&&(s.kind==Kind::Load||s.kind==Kind::Percent)){
   // A small bar for percentages, on the left of the cell; the figure stays right-aligned.
   const int mid=(t.top+t.bottom)/2,width=ui::d(34);RECT track{t.left,mid-ui::d(2),t.left+width,mid+ui::d(2)};
   ui::roundRect(dc,track,ui::d(2),ui::hairline(),CLR_NONE);
   RECT fill=track;fill.right=fill.left+static_cast<LONG>(width*std::clamp(s.last,0.0,100.0)/100.0);
   if(fill.right>fill.left)ui::roundRect(dc,fill,ui::d(2),lineColour(s),CLR_NONE);
   t.left=track.right+ui::d(6);
  }
  figure(dc,cell(r,col),t,level>=2?ui::strong:ui::body,!s.fresh?ui::muted:level>=2?strongTone(level):ui::ink,s.kind);
 }
 else if(col==MaxColumn){const int peak=fixmere_sensors::level(s.limit,s.limit.low?s.low:s.high);figure(dc,cell(r,col),t,ui::body,peak>=2?strongTone(peak):ui::muted,s.kind);}
 else if(col==SensorColumn){
  const auto label=sensorLabel(s);
  const auto font=label!=s.name&&ui::textPx(app.list,ui::body,label.c_str())>t.right-t.left?ui::captionFont:ui::body;
  words(dc,label,t,font,s.fresh?ui::ink:ui::muted,DT_LEFT|DT_VCENTER);
  if(const std::wstring word=s.fresh?statusWord(s):L"";!word.empty()){
   auto old=SelectObject(dc,font);SIZE size{};GetTextExtentPoint32W(dc,label.c_str(),static_cast<int>(label.size()),&size);SelectObject(dc,old);
   const LONG at=t.left+size.cx+ui::d(8);if(at+ui::d(60)<t.right)ui::chip(dc,RECT{at,t.top,t.right,t.bottom},word,level,true);
  }
 }
 else figure(dc,cell(r,col),t,ui::body,ui::muted,s.kind);
 return CDRF_SKIPDEFAULT;
}
void refresh();
// A device card folds or opens its rows, "Cores (n)" its per-core rows (click, Space or Enter; Right opens, Left folds).
// A sensor or core row is added to the session timeline (click, Space or Enter).
void activateRow(int at,int key=0){
 if(app.device==5||at<0||static_cast<std::size_t>(at)>=app.view.size())return;
 const auto& r=app.view[static_cast<std::size_t>(at)];
 if(r.type==RowType::Header||r.type==RowType::Cores){
  const auto& name=app.board.groups()[r.index];auto& set=r.type==RowType::Header?app.folded:app.coresOpen;
  const bool open=r.type==RowType::Header?!set.count(name):set.count(name)!=0;
  if((key==VK_LEFT&&!open)||(key==VK_RIGHT&&open))return;
  if(set.count(name))set.erase(name);else set.insert(name);
  rebuildView();ListView_SetItemState(app.list,at,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);return;
 }
 if(key==VK_LEFT||key==VK_RIGHT)return;
 const auto* s=primary(app.board,r);if(!s||s->kind==Kind::Flag)return;
 if(!(GetWindowLongPtrW(app.timeline,GWL_STYLE)&WS_VISIBLE))return; // no room for the timeline: nothing would change
 if(addSeries(app.picked,{s->group,s->name})){app.preset=Preset::Custom;app.timelineX=-1;say(s->name+L" added to the session timeline",4000);refresh();}
}
LRESULT CALLBACK listHover(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR){
 if(m==WM_MOUSEMOVE||m==WM_MOUSELEAVE){
  int hot=-1;
  if(m==WM_MOUSEMOVE){TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,w,0};TrackMouseEvent(&leave);LVHITTESTINFO hit{};hit.pt={static_cast<short>(LOWORD(b)),static_cast<short>(HIWORD(b))};hot=ListView_SubItemHitTest(w,&hit);}
  if(hot!=app.hot){const int old=app.hot;app.hot=hot;for(int row:{old,hot})if(row>=0)ListView_RedrawItems(w,row,row);}
 }
 return DefSubclassProc(w,m,a,b);
}
// The device tabs as one segmented track: each button paints its slice of the shared track, the chosen one raised in white.
void drawSegment(DRAWITEMSTRUCT* q){
 HDC dc=q->hDC;const RECT r=q->rcItem;const int i=static_cast<int>(q->CtlID)-idDevice;
 HBRUSH card=CreateSolidBrush(ui::white);FillRect(dc,&r,card);DeleteObject(card);
 RECT first{},last{};bool any=false;
 for(std::size_t k=0;k<app.devices.size();++k){if(app.reduced&&k==1)continue;RECT at{};GetWindowRect(app.devices[k],&at);if(!any)first=at;last=at;any=true;}
 RECT track{first.left,first.top,last.right,last.bottom};MapWindowPoints(nullptr,q->hwndItem,reinterpret_cast<POINT*>(&track),2);
 ui::roundRect(dc,track,ui::d(8),ui::tintSoft(),ui::hairline());
 const bool chosen=i==app.device;
 if(chosen){RECT pill=r;InflateRect(&pill,-ui::d(3),-ui::d(3));ui::roundRect(dc,pill,ui::d(6),ui::white,ui::hairline());}
 wchar_t label[32]{};GetWindowTextW(q->hwndItem,label,32);
 words(dc,label,r,chosen?ui::strong:ui::body,chosen?ui::accent:ui::muted,DT_CENTER|DT_VCENTER);
 if((q->itemState&ODS_FOCUS)&&!(q->itemState&ODS_NOFOCUSRECT)){RECT focus=r;InflateRect(&focus,-ui::d(5),-ui::d(5));DrawFocusRect(dc,&focus);}
}

// ---- summary and banner ----
const Series* findFirst(const wchar_t* prefix,const wchar_t* name){
 for(const auto& s:app.board.rows())if(s.fresh&&s.group.rfind(prefix,0)==0&&s.name==name)return &s;
 return nullptr;
}
struct Tile {const Series* reading;const wchar_t* label;const wchar_t* brief;};
// The number cards that have a reading.
std::vector<Tile> summaryTiles(){
 const auto* gpu=findFirst(L"GPU",L"Load");
 const auto* power=findFirst(L"CPU",L"Package power");
 std::vector<Tile> tiles{
  {app.board.hottest(L"CPU"),L"CPU temperature",L"CPU temp"},{findFirst(L"CPU",L"Load (total)"),L"CPU load",L"CPU"},
  {power?power:findFirst(L"System",L"Memory in use"),power?L"CPU power":L"Memory",power?L"Power":L"RAM"},
  {gpu?gpu:app.board.hottest(L"GPU"),gpu?L"GPU load":L"GPU temperature",gpu?L"GPU":L"GPU temp"},
  {findFirst(L"Battery",L"Charge"),L"Battery",L"Battery"},{app.board.hottest(L"Drive"),L"Hottest drive",L"Drive"}
 };
 tiles.erase(std::remove_if(tiles.begin(),tiles.end(),[](const auto& tile){return !tile.reading;}),tiles.end());return tiles;
}
std::wstring summaryLabel(){
 std::wstring out;
 for(const auto& tile:summaryTiles()){const auto& s=*tile.reading;out+=(out.empty()?L"":L", ")+std::wstring(tile.label)+L" "+format(s.kind,s.last);if(s.level()>=2)out+=L" "+std::wstring(statusWord(s));}
 return out;
}
void drawSummary(HDC dc,RECT area){
 HBRUSH ground=CreateSolidBrush(ui::ground);FillRect(dc,&area,ground);DeleteObject(ground);
 const auto* clock=findFirst(L"CPU",L"Clock (average)");
 const auto tiles=summaryTiles();const int count=static_cast<int>(tiles.size());
 if(!count)return;
 const int gap=ui::d(7),width=(area.right-area.left-gap*(count-1))/count;
 int shown=0;
 for(const auto& tile:tiles){
  const auto& s=*tile.reading;
  RECT box{area.left+shown*(width+gap),area.top,area.left+shown*(width+gap)+width,area.bottom};++shown;
  graph::Card card;card.name=tile.label;card.shortName=tile.brief;card.value=format(s.kind,s.last);card.colour=lineColour(s);card.level=s.level();
  const auto cut=s.group.find(L" \x00B7 ");
  if(card.level>=2)card.sub=s.kind==Kind::Temperature?L"Over "+format(s.kind,card.level==3?s.limit.hot:s.limit.warn):statusWord(s);
  else if(s.kind==Kind::Load&&s.group.rfind(L"CPU",0)==0)card.sub=clock?format(clock->kind,clock->last):L"";
  else if(s.kind==Kind::Load&&cut!=std::wstring::npos)card.sub=s.group.substr(cut+3);
  else card.sub=L"Highest "+format(s.kind,s.high);
  drawTrend(dc,graph::card(dc,box,card),s,app.board.elapsed(),true,3.5f);
 }
}
// The timeline's series that have readings, with each one's place in app.picked (its chip and dash).
struct Shown {const Series* series;std::size_t slot;};
std::vector<Shown> shownSeries(){
 std::vector<Shown> out;
 for(std::size_t i=0;i<app.picked.size();++i)if(const auto* s=app.board.find(app.picked[i].first,app.picked[i].second);s&&!s->history.empty())out.push_back({s,i});
 return out;
}
// Each kind's shared range, in the order scaleSlots gives.
struct Scale {Kind kind;double lo,hi;};
std::vector<Scale> scales(const std::vector<Shown>& shown,std::vector<int>& slots){
 std::vector<Kind> kinds;for(const auto& s:shown)kinds.push_back(s.series->kind);
 slots=scaleSlots(kinds);std::vector<Scale> out;
 for(std::size_t i=0;i<shown.size();++i){
  const auto& s=*shown[i].series;const auto at=static_cast<std::size_t>(slots[i]);
  if(at==out.size())out.push_back({s.kind,s.history.front().value,s.history.front().value});
  widen(s,out[at].lo,out[at].hi);
 }
 for(auto& sc:out)if(sc.hi-sc.lo<1e-9){const double room=sc.kind==Kind::Rate||sc.kind==Kind::Throughput||sc.kind==Kind::Bytes?1048576.0:1.0;const bool positive=sc.lo>=0;sc.lo-=room;sc.hi+=room;if(positive)sc.lo=std::max(0.0,sc.lo);} // a flat line
 return out;
}
// "CPU · Load (total)": the device's short name and the sensor.
std::wstring seriesLabel(const Series& s){const auto cut=s.group.find(L" \x00B7 ");return (cut==std::wstring::npos?s.group:s.group.substr(0,cut))+L" \x00B7 "+s.name;}
// The chips under the title: one per series, labelled; a third kind's range is written in its chip.
std::wstring selectedDrive(){
 const int at=ListView_GetNextItem(app.list,-1,LVNI_SELECTED);
 if(app.device!=2||at<0||static_cast<size_t>(at)>=app.view.size())return {};
 const auto& row=app.view[static_cast<size_t>(at)];
 if(row.type==RowType::Header)return app.board.groups()[row.index];
 if(const auto* s=primary(app.board,row))return s->group;
 return {};
}
void status();
void selectPreset(Preset value,const std::wstring& drive){
 app.preset=value;app.drive=drive;app.timelineX=-1;app.presetChecked=false;refresh();
 if(!app.preview&&value!=Preset::Custom){
  portable_settings::Lock lock;
  if(lock.error||!portable_settings::write(fixmere_local::settingsFile(),L"Fixmere Sensors",L"Graph",presetNames[static_cast<int>(value)])){
   say(L"Could not save the graph preset for next time.");status();
  }
 }
}
void graphChoices(){
 const auto drive=selectedDrive();
 HMENU menu=CreatePopupMenu();if(!menu)return;
 for(int i=0;i<=static_cast<int>(Preset::Custom);++i){
  const auto value=static_cast<Preset>(i);
  const bool disabled=value!=Preset::Custom&&presetSeries(app.board,value,drive).empty();
  AppendMenuW(menu,MF_STRING|(disabled?MF_GRAYED:0)|(value==app.preset?MF_CHECKED:0),static_cast<UINT_PTR>(i+1),presetNames[i]);
 }
 RECT r{};GetWindowRect(app.graphMenu,&r);
 const int pick=TrackPopupMenu(menu,TPM_NONOTIFY|TPM_RETURNCMD,r.left,r.bottom,0,app.window,nullptr);
 DestroyMenu(menu);
 if(pick)selectPreset(static_cast<Preset>(pick-1),drive);
}
void refreshChips(){
 setLabel(app.graphMenu,std::wstring(L"Graph: ")+presetNames[static_cast<int>(app.preset)]+L"  \x25BE");
 if(app.preset!=Preset::Custom&&!app.board.rows().empty()){
  auto next=presetSeries(app.board,app.preset,app.drive);
  if(!app.presetChecked||showsMore(app.picked,next)||replaces(app.board,app.picked,next)){
   if(next.size()<TimelineSeries)say(next.empty()?L"No current readings for this graph. Choose another preset.":L"Graph shows available sensors only.",5000);
   app.picked=std::move(next);app.presetChecked=true;
  }
 }
#ifdef FIXMERE_SENSORS_PREVIEW
 if(app.threeSeries&&app.picked.size()<TimelineSeries){
  if(const auto* s=findFirst(L"CPU",L"Clock (average)"))addSeries(app.picked,{s->group,s->name});
  if(const auto* s=app.board.hottest(L""))addSeries(app.picked,{s->group,s->name});
  else if(const auto* m=findFirst(L"System",L"Memory in use"))addSeries(app.picked,{m->group,m->name});
 }
#endif
 const auto shown=shownSeries();std::vector<int> slots;const auto ranges=scales(shown,slots);
 for(std::size_t i=0;i<app.chips.size();++i){
  std::wstring label;
  if(i<app.picked.size()){
   const auto* s=app.board.find(app.picked[i].first,app.picked[i].second);label=s?seriesLabel(*s):app.picked[i].second;
   for(std::size_t k=0;k<shown.size();++k)if(shown[k].slot==i&&slots[k]==2){const auto& sc=ranges[2];auto low=format(sc.kind,sc.lo);const auto space=low.rfind(L' ');if(space!=std::wstring::npos&&sc.kind!=Kind::Duration)low.resize(space);label+=L"  "+low+L"\x2013"+format(sc.kind,sc.hi);}
  }
  RECT chip{};GetClientRect(app.chips[i],&chip);
  if(label.rfind(L"Drive ",0)==0&&ui::textPx(app.window,ui::body,label.c_str())+ui::d(60)>chip.right){
   const auto split=label.find(L" · ");
   if(split!=label.npos){
    const auto metric=label.substr(split+3);
    label=L"D"+label.substr(6,split-6)+L" "+(metric==L"Temperature"?L"Temp":metric==L"Read activity"?L"Read":metric==L"Write activity"?L"Write":metric);
   }
  }
  if(ui::highContrast&&!label.empty())label+=L"  \x00D7";
  setLabel(app.chips[i],label);
  const bool want=!label.empty()&&(GetWindowLongPtrW(app.timeline,GWL_STYLE)&WS_VISIBLE); /* no chips without the timeline */if(want!=(IsWindowVisible(app.chips[i])!=FALSE))ShowWindow(app.chips[i],want?SW_SHOWNA:SW_HIDE);
  InvalidateRect(app.chips[i],nullptr,FALSE);
 }
}
// A chip: the line sample in its colour and dash, the label, and a cross; clicking it removes the series.
void drawChip(DRAWITEMSTRUCT* q){
 HDC dc=q->hDC;const RECT r=q->rcItem;const std::size_t i=static_cast<std::size_t>(q->CtlID-idChip);
 HBRUSH card=CreateSolidBrush(ui::white);FillRect(dc,&r,card);DeleteObject(card);
 const bool hot=GetPropW(q->hwndItem,L"FixmereHover")!=nullptr;
 RECT pill=r;InflateRect(&pill,-ui::d(1),-ui::d(2));ui::roundRect(dc,pill,ui::d(12),hot?ui::tintAccent():ui::tintSoft(),ui::hairline());
 const Series* s=i<app.picked.size()?app.board.find(app.picked[i].first,app.picked[i].second):nullptr;
 const int y=(r.top+r.bottom)/2;
 if(s)graph::sample(dc,r.left+ui::d(10),y,ui::d(20),timelineColour(i,*s),static_cast<graph::Dash>(i));
 wchar_t label[160]{};GetWindowTextW(q->hwndItem,label,160);
 LONG end=r.right-ui::d(24);
 if(s&&s->fresh){const auto value=format(s->kind,s->last);const LONG left=end-ui::textPx(q->hwndItem,ui::strong,value.c_str())-ui::d(4); /* the current value stays; a name that is too long is shortened */
  if(r.left+ui::d(76)<=left){words(dc,value,RECT{left,r.top,end,r.bottom},ui::strong,ui::ink,DT_LEFT|DT_VCENTER);end=left-ui::d(4);}}
 words(dc,label,RECT{r.left+ui::d(36),r.top,end,r.bottom},ui::body,ui::ink,DT_LEFT|DT_VCENTER);
 words(dc,L"\x00D7",RECT{r.right-ui::d(24),r.top,r.right-ui::d(8),r.bottom},ui::body,ui::muted,DT_CENTER|DT_VCENTER);
 if((q->itemState&ODS_FOCUS)&&!(q->itemState&ODS_NOFOCUSRECT)){RECT focus=pill;InflateRect(&focus,-ui::d(3),-ui::d(3));DrawFocusRect(dc,&focus);}
}
// Where the timeline draws: the first kind's scale is labelled on the left, the second on the right.
RECT timelinePlot(RECT box){return {box.left+ui::d(12),box.top+ui::d(10),box.right-ui::d(12),box.bottom-ui::d(24)};}
RECT timelineTrace(RECT plot,std::size_t ranges){const int gutter=ui::d(72);return {plot.left+gutter,plot.top+ui::d(9),plot.right-(ranges>1?gutter:ui::d(5)),plot.bottom-ui::d(9)};}
// A series' nearest sample to a moment; the live value when it is nearer.
double valueAt(const Series& s,double at,double span){
 auto point=std::lower_bound(s.history.begin(),s.history.end(),at,[](const auto& p,double t){return p.at<t;});
 if(point==s.history.end()||(point!=s.history.begin()&&std::prev(point)->at+point->at>2*at))--point;
 return s.fresh&&std::fabs(span-at)<std::fabs(point->at-at)?s.last:point->value;
}
// The timeline for the keyboard and for screen readers: the name holds the values the guide line shows.
RECT timelineTrace(){RECT box{};GetClientRect(app.timeline,&box);std::vector<int> slots;return timelineTrace(timelinePlot(box),scales(shownSeries(),slots).size());}
void nameTimeline(){
 std::wstring name=L"Session timeline";const auto shown=shownSeries();const double span=app.board.elapsed();const RECT trace=timelineTrace();
 if(!shown.empty()&&span>0.0&&trace.right>trace.left&&app.timelineX>=trace.left&&app.timelineX<=trace.right){
  const double at=span*(app.timelineX-trace.left)/(trace.right-trace.left);name+=L", "+number(at,0)+L" s";
  for(const auto& s:shown)name+=L", "+seriesLabel(*s.series)+L" "+format(s.series->kind,valueAt(*s.series,at,span));
 }
 setLabel(app.timeline,name);
}
void moveTimeline(int x){if(x!=app.timelineX){app.timelineX=x;nameTimeline();InvalidateRect(app.timeline,nullptr,FALSE);}}
void drawTimeline(HDC dc,RECT box){
 HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&box,back);DeleteObject(back);
 const RECT plot=timelinePlot(box);
 const auto shown=shownSeries();const double span=app.board.elapsed();
 if(shown.empty()){words(dc,app.picked.empty()?L"Select a sensor row below to chart it here (up to 3)":L"Waiting for readings\x2026",plot,ui::captionFont,ui::muted,DT_CENTER|DT_VCENTER);return;}
 std::vector<int> slots;const auto ranges=scales(shown,slots);
 const RECT trace=timelineTrace(plot,ranges.size());
 for(std::size_t k=0;k<ranges.size()&&k<2;++k){
  const UINT align=k==0?DT_RIGHT:DT_LEFT;const LONG left=k==0?plot.left+ui::d(4):trace.right+ui::d(9),right=k==0?trace.left-ui::d(6):plot.right-ui::d(4);
  words(dc,format(ranges[k].kind,ranges[k].hi),RECT{left,trace.top-ui::d(8),right,trace.top+ui::d(8)},ui::captionFont,ui::muted,align|DT_VCENTER);
  words(dc,format(ranges[k].kind,ranges[k].lo),RECT{left,trace.bottom-ui::d(8),right,trace.bottom+ui::d(8)},ui::captionFont,ui::muted,align|DT_VCENTER);
 }
 HBRUSH grid=CreateSolidBrush(ui::hairline());
 for(int k=0;k<3;++k){const LONG y=trace.top+(trace.bottom-trace.top)*k/2;const RECT line{trace.left,y,trace.right,y+std::max(1,ui::d(1))};FillRect(dc,&line,grid);}
 DeleteObject(grid);
 // Only the first line is filled, and it is drawn first, so the others stay readable over it.
 for(std::size_t k=0;k<shown.size();++k){const auto& s=*shown[k].series;const auto& sc=ranges[static_cast<std::size_t>(slots[k])];drawTrend(dc,trace,s,span,sc.lo,sc.hi,{timelineColour(shown[k].slot,s),static_cast<graph::Dash>(shown[k].slot),k==0,s.fresh});}
 words(dc,L"Session start",{plot.left,plot.bottom,plot.right,box.bottom},ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
 words(dc,span<60.0?number(span,0)+L" s":number(span/60.0,1)+L" min",{plot.left,plot.bottom,plot.right,box.bottom},ui::captionFont,ui::muted,DT_RIGHT|DT_VCENTER);
#ifdef FIXMERE_SENSORS_PREVIEW
 if(app.pinHover)app.timelineX=trace.left+(trace.right-trace.left)*3/5;
#endif
 if(app.timelineX<trace.left||app.timelineX>trace.right||trace.right<=trace.left||span<=0.0)return;
 const double at=span*(app.timelineX-trace.left)/(trace.right-trace.left);
 const LONG x=trace.left+static_cast<LONG>((trace.right-trace.left)*at/span);
 HPEN guide=CreatePen(PS_SOLID,1,ui::accent);auto old=SelectObject(dc,guide);
 MoveToEx(dc,x,trace.top,nullptr);LineTo(dc,x,trace.bottom);SelectObject(dc,old);DeleteObject(guide);
 const int width=ui::d(230),line=ui::d(17);
 const LONG left=std::clamp(x+ui::d(8)+width<=plot.right?x+ui::d(8):x-ui::d(8)-width,plot.left,plot.right-width);
 RECT tip{left,plot.top+ui::d(3),left+width,plot.top+ui::d(8)+line*static_cast<int>(shown.size()+1)};
 ui::roundRect(dc,tip,ui::d(6),ui::white,ui::hairline());
 words(dc,number(at,0)+L" s",RECT{tip.left+ui::d(10),tip.top+ui::d(4),tip.right-ui::d(8),tip.top+ui::d(4)+line},ui::strong,ui::ink,DT_LEFT|DT_VCENTER);
 for(std::size_t k=0;k<shown.size();++k){
  const auto& s=*shown[k].series;const LONG top=tip.top+ui::d(4)+line*static_cast<int>(k+1),mid=top+line/2;
  graph::sample(dc,tip.left+ui::d(10),mid,ui::d(16),timelineColour(shown[k].slot,s),static_cast<graph::Dash>(shown[k].slot));
  words(dc,s.name,RECT{tip.left+ui::d(32),top,tip.right-ui::d(78),top+line},ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
  words(dc,format(s.kind,valueAt(s,at,span)),RECT{tip.right-ui::d(78),top,tip.right-ui::d(10),top+line},ui::body,ui::ink,DT_RIGHT|DT_VCENTER);
 }
}
LRESULT CALLBACK timelineProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR){
 if(m==WM_MOUSEMOVE||m==WM_MOUSELEAVE){
  if(m==WM_MOUSEMOVE){TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,w,0};TrackMouseEvent(&leave);}
  moveTimeline(m==WM_MOUSEMOVE?static_cast<short>(LOWORD(b)):-1);
 }
 // Left and Right move the guide line, as pointing does.
 if(m==WM_GETDLGCODE)return DLGC_STATIC|DLGC_WANTARROWS;
 if(m==WM_SETFOCUS||m==WM_KILLFOCUS){if(m==WM_KILLFOCUS)moveTimeline(-1);InvalidateRect(w,nullptr,FALSE);}
 if(m==WM_KEYDOWN&&(a==VK_LEFT||a==VK_RIGHT)){
  const RECT trace=timelineTrace();
  if(!shownSeries().empty()&&trace.right>trace.left)
   moveTimeline(app.timelineX<trace.left||app.timelineX>trace.right?(a==VK_RIGHT?trace.left:trace.right):std::clamp<int>(app.timelineX+(a==VK_RIGHT?ui::d(4):-ui::d(4)),trace.left,trace.right));
  return 0;
 }
 return DefSubclassProc(w,m,a,b);
}
void drawBanner(HDC dc,RECT area){
 const auto& rows=app.board.rows();const int worst=app.board.worst();const Series* top=nullptr;
 for(const auto& s:rows)if(s.level()==worst&&worst>=2&&(!top||s.last>top->last))top=&s;
 std::wstring headline=rows.empty()?L"Reading sensors…":top?alarmText(*top,worst):app.board.hottest(L"CPU")?L"All readings are within their limits":L"Readings are within their limits; processor temperature not read";
 std::wstring rest;
 if(!app.pawnReady&&!app.missing.empty())rest=app.missing.front()+(canInstallPawn()?L". Install PawnIO to add it.":L".");
 if(top&&top->name==L"Battery health")headline=L"Battery health "+format(top->kind,top->last)+L" of design capacity";
 if(app.paused)headline=L"Paused \x00b7 "+headline;
 ui::banner(dc,area,rows.empty()||(worst<2&&!app.board.hottest(L"CPU"))?0:worst>=2?worst:1,headline,ui::ground,ui::d(30));
 setLabel(app.banner,rest.empty()?headline:headline+L". "+rest); // for screen readers: the headline changes with the readings
 words(dc,rest,RECT{area.left+ui::d(50),area.top+ui::d(28),area.right-ui::d(12),area.bottom-ui::d(6)},ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
}

void layout();
void status(){
 std::wstring s;
 if(!app.message.empty()&&GetTickCount64()<app.messageUntil)s=app.message;
 else if(app.installing)s=L"Installing PawnIO…";
 else if(app.csvFile!=INVALID_HANDLE_VALUE
#ifdef FIXMERE_SENSORS_PREVIEW
         ||app.csvPreview
#endif
 ){
  const auto interval=std::to_wstring(app.csvInterval/1000)+L" s";
  s=(app.paused?L"CSV paused \x00b7 every ":L"CSV logging every ")+interval+L" \x00b7 "+std::to_wstring(app.csvLines)+L" samples";
 }
 else{std::size_t live=0;for(const auto& r:app.board.rows())live+=r.fresh;s=std::to_wstring(live)+L" sensors read every second";
  if(bench_log::lastFolder().empty())s+=L" · choose a report folder in Fixmere to save or log";}
 setLabel(app.status,s);ui::named(app.status,s.c_str()); /* an announced name stays until it is set again */
}
// The end or failure of work is also said to screen readers.
void tell(const std::wstring& text,ULONGLONG ms=8000){say(text,ms);status();ui::announce(app.status,text.c_str());}
void refresh(){
 rebuildView();refreshChips();setLabel(app.summary,summaryLabel());nameTimeline();for(HWND w:{app.summary,app.banner,app.timeline})InvalidateRect(w,nullptr,FALSE);
 const bool folder=!bench_log::lastFolder().empty(),hasRows=!app.board.rows().empty();
 EnableWindow(app.save,hasRows);EnableWindow(app.log,(folder&&hasRows)||app.csvFile!=INVALID_HANDLE_VALUE
#ifdef FIXMERE_SENSORS_PREVIEW
  ||app.csvPreview
#endif
 );
 const bool showPawn=canInstallPawn();if(showPawn!=(IsWindowVisible(app.pawn)!=FALSE)){ShowWindow(app.pawn,showPawn?SW_SHOWNA:SW_HIDE);layout();}
 status();
}

// ---- tick, CSV and report ----
bool writeUtf8(HANDLE f,const std::wstring& text){const int n=WideCharToMultiByte(CP_UTF8,0,text.c_str(),static_cast<int>(text.size()),nullptr,0,nullptr,nullptr);if(n<=0)return true;
 std::string b(static_cast<std::size_t>(n),'\0');WideCharToMultiByte(CP_UTF8,0,text.c_str(),static_cast<int>(text.size()),b.data(),n,nullptr,nullptr);DWORD wrote=0;return WriteFile(f,b.data(),static_cast<DWORD>(n),&wrote,nullptr)&&wrote==static_cast<DWORD>(n);}
void stopLog(bool failed=false){
 stay_awake::set(false);
#ifdef FIXMERE_SENSORS_PREVIEW
 if(app.csvPreview){app.csvPreview=false;setLabel(app.log,L"Log to CSV");EnableWindow(app.logInterval,TRUE);status();return;}
#endif
 if(app.csvFile==INVALID_HANDLE_VALUE)return;CloseHandle(app.csvFile);app.csvFile=INVALID_HANDLE_VALUE;setLabel(app.log,L"Log to CSV");EnableWindow(app.logInterval,TRUE);
 if(!app.preview)bench_log::append(bench_log::lastFolder(),{bench_log::now(),L"Fixmere Sensors",L"Sensor log",app.csvPath,L"",L"",std::to_wstring(app.csvLines)+L" lines"});
 if(failed)tell(L"The log stopped: writing to "+app.csvPath+L" failed",10000);
 else say(L"Log saved to "+app.csvPath+L" ("+std::to_wstring(app.csvLines)+L" lines)",10000);
}
void startLog(){
 if(app.board.rows().empty())return;
 const auto folder=bench_log::lastFolder();if(folder.empty()||!bench_log::plainFolder(folder)){say(L"Choose a report folder in Fixmere first");status();return;}
 app.csvPath=folder+(folder.back()==L'\\'?L"":L"\\")+L"Fixmere Sensors-log-"+stampName()+L".csv";
 app.csvFile=CreateFileW(app.csvPath.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 if(app.csvFile==INVALID_HANDLE_VALUE){say(L"Could not create "+app.csvPath);status();return;}
 const auto interval=SendMessageW(app.logInterval,CB_GETCURSEL,0,0);
 app.csvInterval=interval>=0&&interval<static_cast<LRESULT>(std::size(CsvIntervals))?CsvIntervals[interval]:CsvIntervals[0];
 app.csvNext=GetTickCount64();app.csvLines=0;if(!writeUtf8(app.csvFile,L"\xFEFF"+app.csv.start(app.board))){stopLog(true);return;}
 stay_awake::set(true); // a log with a gap of a night is of no use
 EnableWindow(app.logInterval,FALSE);setLabel(app.log,L"Stop log");status();
}
void applyTick(){
 std::vector<Reading> readings;{std::lock_guard<std::mutex> g(app.lock);if(!app.tickReady)return;readings=std::move(app.tick);app.missing=app.tickMissing;app.pawnReady=app.tickPawn;app.tickReady=false;}
 if(app.paused)return;
 const auto stamp=clockNow();app.board.update(readings,static_cast<double>(GetTickCount64()-app.since)/1000.0,stamp.substr(11));
 const auto now=GetTickCount64();
 if(app.csvFile!=INVALID_HANDLE_VALUE&&now>=app.csvNext){
  app.csvNext+=((now-app.csvNext)/app.csvInterval+1)*app.csvInterval;
  if(writeUtf8(app.csvFile,app.csv.line(app.board,stamp)))++app.csvLines;else stopLog(true);
 }
 refresh();
}
bool copyText(const std::wstring& text){if(!OpenClipboard(app.window))return false;EmptyClipboard();const auto bytes=(text.size()+1)*sizeof(wchar_t);HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE,bytes);bool ok=false;if(h){if(void* p=GlobalLock(h)){memcpy(p,text.c_str(),bytes);GlobalUnlock(h);ok=SetClipboardData(CF_UNICODETEXT,h)!=nullptr;}if(!ok)GlobalFree(h);}CloseClipboard();return ok;}
void saveReport(){
 const auto text=report(app.board,app.missing,bench_log::now(),computerName(),static_cast<double>(GetTickCount64()-app.since)/1000.0);
 const auto folder=bench_log::lastFolder();std::wstring outcome;
 if(!folder.empty()&&bench_log::plainFolder(folder)){const auto path=folder+(folder.back()==L'\\'?L"":L"\\")+L"Fixmere Sensors-report-"+stampName()+L".txt";
  if(atomic_text_save::save(path,L"\xFEFF"+text,atomic_text_save::Mode::CreateOnly)){if(!app.preview)bench_log::append(folder,{bench_log::now(),L"Fixmere Sensors",L"Report",path,L"",L"",std::to_wstring(app.board.worst()>=3?1:0)+L" over the limit"});outcome=L"Report saved to "+path;}}
 if(outcome.empty())outcome=!ui::offerCopy(app.window,L"Fixmere Sensors",folder.empty())?L"Report not saved":copyText(text)?L"Report copied to the clipboard":L"Could not save or copy the report";
 say(outcome);status();
}

// ---- PawnIO, with the technician's consent (as in WDIAG) ----
void askPawn(){
 if(!canInstallPawn())return;
 TASKDIALOG_BUTTON buttons[]={{401,L"Install PawnIO and show the processor's sensors\nA signed driver, installed in a few seconds. Fixmere Sensors removes it when it closes unless you keep it."},{402,L"Not now\nEverything else is still shown."}};
 TASKDIALOGCONFIG c{};c.cbSize=sizeof(c);c.hwndParent=app.window;c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_USE_COMMAND_LINKS|TDF_SIZE_TO_CONTENT;c.pszWindowTitle=L"Fixmere Sensors";c.pszMainIcon=TD_INFORMATION_ICON;
 c.pszMainInstruction=L"Show the processor temperature, power and throttling?";c.pszContent=L"Windows does not report them without a driver. PawnIO is the free, signed driver that LibreHardwareMonitor also uses; Fixmere Sensors only reads the processor's sensors through it.";
 c.pszVerificationText=L"Keep PawnIO installed on this PC";c.cButtons=2;c.pButtons=buttons;c.nDefaultButton=401;
 BOOL keep=FALSE;if(ui::askChoice(c,{{{401,0xE896},{402,0xE72A}}},&keep)!=401)return;
 app.installing=true;refresh();const HWND target=app.window;const auto folder=app.pawnFolder;const bool kept=keep!=FALSE;
 try{
  app.installer=std::thread([target,folder,kept]{
   {
    pawnio::Gate gate;
    if(gate.acquire(0)==WAIT_OBJECT_0){
     app.installOk=pawnio::install(kept,app.installWhy,folder);
    }else{
     app.installOk=false;app.installWhy=L"PawnIO is busy; try again after diagnostics finish";
    }
   }
   app.installDone=true;PostMessageW(target,PawnDone,0,0);
  });
 }catch(const std::system_error&){app.installing=false;say(L"Could not start the PawnIO installer",12000);refresh();}
}
void pawnDone(){
 if(!app.installDone.exchange(false))return;
 app.installer.join();app.installing=false;
 if(app.installOk){app.wantPawn=true;{std::lock_guard<std::mutex> g(app.lock);app.retryPawn=true;}app.wake.notify_all();tell(L"PawnIO is ready; the processor's sensors appear in a moment");}
 else tell(L"PawnIO could not be installed: "+app.installWhy,12000);
 refresh();
}

// ---- window ----
void layout(){
 RECT c{};GetClientRect(app.window,&c);const int w=MulDiv(c.right,96,static_cast<int>(ui::dpi)),h=MulDiv(c.bottom,96,static_cast<int>(ui::dpi)),pad=16,gap=8;
 ui::place(ui::brandControl,16,11,28,28);const int titleWidth=ui::labelWidth(app.heading),subtitleX=52+titleWidth+14;ui::place(app.heading,52,10,titleWidth,30);ui::place(app.pause,w-pad-100,10,100,30);ui::place(app.reset,w-pad-100-gap-100,10,100,30);
 ui::place(app.graphMenu,w-pad-416,10,200,30);
 const int subtitleRight=w-pad-416-12;SIZE need{};{HDC dc=GetDC(app.subtitle);auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(app.subtitle,WM_GETFONT,0,0)));GetTextExtentPoint32W(dc,Subtitle,static_cast<int>(wcslen(Subtitle)),&need);SelectObject(dc,old);ReleaseDC(app.subtitle,dc);}
 ShowWindow(app.subtitle,ui::d(subtitleRight-subtitleX)>=need.cx?SW_SHOWNA:SW_HIDE);ui::place(app.subtitle,subtitleX,10,std::max(1,subtitleRight-subtitleX),30);
 const bool pawn=IsWindowVisible(app.pawn)!=FALSE;
 ui::place(app.summary,pad,48,w-2*pad,89);ui::place(app.banner,pad,143,w-2*pad-(pawn?150+gap:0),49);if(pawn)ui::place(app.pawn,w-pad-150,151,150,32);
 const int bar=h-58,bottom=bar-10;
 const bool charted=bottom-355>=150; /* a short window (200% on a small screen) gives the timeline's place to the sensor rows */const int top=charted?355:200;for(HWND part:{app.listTitle,app.timeline,app.graphMenu})ShowWindow(part,charted?SW_SHOWNA:SW_HIDE);
 ui::actionBar(app.window,bar);ui::place(app.save,pad,h-45,112,32);ui::place(app.log,pad+120,h-45,112,32);ui::place(app.close,w-pad-90,h-45,90,32);
 ui::place(app.logInterval,pad+239,h-45,70,140);
 ui::place(app.status,pad+321,h-49,std::max(1,w-pad-100-(pad+321)),40);
 ui::clearCards(app.window);if(charted)ui::card(app.window,pad,200,w-2*pad,145);ui::card(app.window,pad,top,w-2*pad,bottom-top);
 ui::place(app.listTitle,pad+13,207,160,26);
 {const int room=w-pad*2-183,each=std::min(320,(room-2*gap)/static_cast<int>(TimelineSeries));for(std::size_t i=0;i<app.chips.size();++i)ui::place(app.chips[i],pad+170+static_cast<int>(i)*(each+gap),205,each,30);}
 ui::place(app.timeline,pad+8,239,w-2*pad-16,99);
 int deviceX=pad+8;
 for(std::size_t i=0;i<app.devices.size();++i){if(app.reduced&&i==1)continue;
  ui::place(app.devices[i],deviceX,top+7,84,30);deviceX+=84; /* flush: one segmented track */
 }
 ui::place(app.list,pad+8,top+42,w-2*pad-16,std::max(1,bottom-top-50));
 const int room=w-2*pad-16-MulDiv(ui::scrollbarWidth(app.list),96,static_cast<int>(ui::dpi))-6;const bool compact=room<820;
 const int numberWidth=compact?76:98;
 const int sensor=std::clamp(room-105-3*numberWidth-(compact?80:175),160,app.device==2?254:320);
 const int fixed[]={105,app.device==2?numberWidth:96,app.device==2?numberWidth:96,
  app.device==2?numberWidth:compact?0:98,app.device==2?std::max(80,room-sensor-105-3*numberWidth):compact?140:175};
 int remaining=room;for(int width:fixed)remaining-=width;
 ListView_SetColumnWidth(app.list,0,ui::d(app.device==5?room:app.device==2?sensor:std::max(140,remaining)));
 for(int i=0;i<5;++i)ListView_SetColumnWidth(app.list,i+1,app.device==5?0:ui::d(fixed[i]));
 LVCOLUMNW header{};header.mask=LVCF_TEXT;header.pszText=const_cast<wchar_t*>(app.device==5?L"Time and session event":L"Sensor");ListView_SetColumn(app.list,0,&header);
 // Snap the viewport to complete sensor rows, including the native header.
 RECT first{},bounds{};
 if(ListView_GetItemRect(app.list,0,&first,LVIR_BOUNDS)&&first.bottom>first.top){
  GetClientRect(app.list,&bounds);
  const int excess=(bounds.bottom-first.top)%(first.bottom-first.top);
  if(excess>0&&ListView_GetCountPerPage(app.list)>0){
   GetWindowRect(app.list,&bounds);
   SetWindowPos(app.list,nullptr,0,0,bounds.right-bounds.left,bounds.bottom-bounds.top-excess,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
  }
 }
 refreshChips();
 ui::laidOut(app.window);
}
HWND makeList(HWND w){
 HWND list=CreateWindowExW(0,WC_LISTVIEWW,L"Sensors",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_OWNERDATA|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_SHAREIMAGELISTS|LVS_NOSORTHEADER,0,0,1,1,w,(HMENU)(INT_PTR)idList,nullptr,nullptr);
 SendMessageW(list,WM_SETFONT,(WPARAM)ui::body,FALSE);ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);int i=0;
 for(const auto* head:{L"Sensor",L"Now",L"Min",L"Max",L"Average",L"Session"}){LVCOLUMNW col{};col.mask=LVCF_TEXT|LVCF_WIDTH|LVCF_FMT;col.fmt=i>0&&i<5?LVCFMT_RIGHT:LVCFMT_LEFT;col.pszText=const_cast<wchar_t*>(head);col.cx=100;ListView_InsertColumn(list,i++,&col);}
 ui::modern(list);ui::polishList(list);ListView_SetImageList(list,app.rows,LVSIL_SMALL);SetWindowSubclass(list,listHover,9,0);return list;
}
void setPaused(bool on){app.paused=on;app.hold=on;if(on)app.board.pause();setLabel(app.pause,on?L"Resume":L"Pause");InvalidateRect(app.banner,nullptr,FALSE);status();}
LRESULT CALLBACK windowProc(HWND w,UINT m,WPARAM a,LPARAM b){if(LRESULT painted=0;ui::paintSurface(w,m,painted))return painted;
 switch(m){
 case WM_CREATE:{app.window=w;SetPropW(w,L"FixmereCanvas",(HANDLE)1);ui::init(w);ui::surface(w);ui::symbolSize(ui::brandControl,28);
  app.heading=ui::canvasText(w,L"Fixmere Sensors",idHeading,ui::section);app.subtitle=ui::canvasText(w,Subtitle,idSubtitle,nullptr,SS_CENTERIMAGE|SS_ENDELLIPSIS);ui::secondary(app.subtitle);
  app.graphMenu=ui::button(w,L"Graph",idPreset);
  if(tool_links::route(tool_links::Kind::Temperatures))app.preset=Preset::Temperatures; /* opened from WDIAG */
  else if(!app.preview)app.preset=savedPreset(portable_settings::read(fixmere_local::settingsFile(),L"Fixmere Sensors",L"Graph").value_or(L""));
  app.reset=ui::button(w,L"Reset",idReset);app.pause=ui::button(w,L"Pause",idPause,true);
  for(auto [slot,id]:{std::pair<HWND*,int>{&app.summary,idSummary},{&app.banner,idBanner}})*slot=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,w,(HMENU)(INT_PTR)id,nullptr,nullptr);
  app.pawn=ui::button(w,L"Install PawnIO…",idPawn);ShowWindow(app.pawn,SW_HIDE);
  app.listTitle=ui::text(w,L"Session timeline",idListTitle,ui::strong,SS_CENTERIMAGE);
  app.timeline=CreateWindowExW(0,L"STATIC",L"Session timeline",WS_CHILD|WS_VISIBLE|WS_TABSTOP|SS_OWNERDRAW|SS_NOTIFY,0,0,1,1,w,(HMENU)(INT_PTR)idTimeline,nullptr,nullptr);
  SetWindowSubclass(app.timeline,timelineProc,1,0);
  for(std::size_t i=0;i<app.chips.size();++i){app.chips[i]=ui::button(w,L"",idChip+static_cast<int>(i));ShowWindow(app.chips[i],SW_HIDE);}
#ifdef FIXMERE_SENSORS_PREVIEW
  if(!app.storagePreview)
#endif
   app.coreClasses=coreClasses();
  constexpr const wchar_t* labels[]={L"CPU",L"Graphics",L"Storage",L"Battery",L"System",L"Events"};
  for(std::size_t i=0;i<app.devices.size();++i)app.devices[i]=ui::button(w,labels[i],idDevice+static_cast<int>(i));
  if(app.reduced)ShowWindow(app.devices[1],SW_HIDE);
  ui::choose(app.devices.data(),static_cast<int>(app.devices.size()),app.device);
  app.rows=ImageList_Create(1,ui::d(26),ILC_COLOR32,1,0);app.list=makeList(w);
  app.save=ui::button(w,L"Save report",idSave);app.log=ui::button(w,L"Log to CSV",idLog);app.close=ui::button(w,L"Close",idClose);
  app.logInterval=CreateWindowExW(0,WC_COMBOBOXW,L"CSV interval",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST,0,0,1,1,w,(HMENU)(INT_PTR)idLogInterval,nullptr,nullptr);
  for(const auto* interval:{L"1 s",L"5 s",L"15 s",L"60 s"})SendMessageW(app.logInterval,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(interval));
  SendMessageW(app.logInterval,CB_SETCURSEL,0,0);SendMessageW(app.logInterval,WM_SETFONT,reinterpret_cast<WPARAM>(ui::body),FALSE);ui::dropdown(app.logInterval);
#ifdef FIXMERE_SENSORS_PREVIEW
  if(app.storagePreview){
   app.preset=Preset::Storage;
   for(int i=0;i<8;++i)storageSample(i);
   setPaused(true);
  }else if(app.csvPreview){
   SendMessageW(app.logInterval,CB_SETCURSEL,2,0);
   app.csvInterval=CsvIntervals[2];
   app.csvLines=8;
   for(int sample=0;sample<8;++sample)
    app.board.update({{L"CPU",L"Utilization",Kind::Load,18.0+sample,{}},
                      {L"CPU",L"Effective clock",Kind::Clock,2200.0+50*sample,{}},
                      {L"Drive 0",L"Temperature",Kind::Temperature,36.0,{}}},sample*15.0,L"10:00");
   EnableWindow(app.logInterval,FALSE);
   setLabel(app.log,L"Stop log");
   setPaused(true);
  }
#endif
  app.status=ui::text(w,L"",idStatus,ui::captionFont,SS_LEFT|SS_NOPREFIX);ui::secondary(app.status);ui::centred(app.status);
  app.pawnFolder=findPawnFolder();app.wantPawn=!app.preview&&(!app.reduced||pawnio::shipped(app.pawnFolder))&&pawnio::present();app.since=GetTickCount64();
#ifdef FIXMERE_SENSORS_PREVIEW
  if(!app.csvPreview&&!app.storagePreview)
#endif
   app.worker=std::thread(work,w);
  SetTimer(w,1,1000,nullptr);layout();refresh();return 0;}
 case TickReady:applyTick();return 0;
 case PawnDone:pawnDone();return 0;
 case WM_SIZE:layout();return 0;
 case WM_DPICHANGED:ui::changeDpi(w,a,b);ui::symbolSize(ui::brandControl,28);ui::rowHeight(app.rows,{app.list},26);layout();return 0;
 case WM_SETTINGCHANGE:if(!ui::settingsChanged(a,b))return 0;[[fallthrough]];case WM_THEMECHANGED:case WM_SYSCOLORCHANGE:ui::changeDpi(w,MAKELONG(ui::dpi,ui::dpi),0);layout();return 0;
 case WM_GETMINMAXINFO:{auto info=reinterpret_cast<MINMAXINFO*>(b);info->ptMinTrackSize=ui::minimumTrack(w,720,600);return 0;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:return ui::color(reinterpret_cast<HDC>(a),reinterpret_cast<HWND>(b));
 case WM_DRAWITEM:{auto item=reinterpret_cast<DRAWITEMSTRUCT*>(b);const auto id=static_cast<int>(item->CtlID);
  if(id==idTimeline){ui::buffered(item,[](DRAWITEMSTRUCT* q){drawTimeline(q->hDC,q->rcItem);if(GetFocus()==q->hwndItem){RECT focus=q->rcItem;InflateRect(&focus,-ui::d(2),-ui::d(2));DrawFocusRect(q->hDC,&focus);}});return TRUE;}
  if(id==idSummary){ui::buffered(item,[](DRAWITEMSTRUCT* q){drawSummary(q->hDC,q->rcItem);});return TRUE;}if(id==idBanner){ui::buffered(item,[](DRAWITEMSTRUCT* q){drawBanner(q->hDC,q->rcItem);});return TRUE;}
  if(!ui::highContrast&&id>=idDevice&&id<idDevice+static_cast<int>(app.devices.size())){ui::buffered(item,[](DRAWITEMSTRUCT* q){drawSegment(q);});return TRUE;}
  if(!ui::highContrast&&id>=idChip&&id<idChip+static_cast<int>(app.chips.size())){ui::buffered(item,[](DRAWITEMSTRUCT* q){drawChip(q);});return TRUE;}
  if(ui::drawButton(b))return TRUE;break;}
 case WM_NOTIFY:{auto header=reinterpret_cast<NMHDR*>(b);
  if(header->hwndFrom==app.list){
   if(LRESULT shown=0;grouped::emptyText(b,shown,app.list,emptyListText()))return shown;
   if(header->code==NM_CUSTOMDRAW)return drawRow(reinterpret_cast<NMLVCUSTOMDRAW*>(b));
   if(header->code==NM_CLICK){activateRow(reinterpret_cast<NMITEMACTIVATE*>(b)->iItem);return 0;}
   if(header->code==LVN_KEYDOWN){const int key=reinterpret_cast<NMLVKEYDOWN*>(b)->wVKey;if(key==VK_SPACE||key==VK_RETURN||key==VK_LEFT||key==VK_RIGHT)activateRow(ListView_GetNextItem(app.list,-1,LVNI_FOCUSED),key);return 0;}
   if(header->code==LVN_GETDISPINFOW){auto info=reinterpret_cast<NMLVDISPINFOW*>(b);const auto row=static_cast<std::size_t>(info->item.iItem);if(row<app.view.size()&&(info->item.mask&LVIF_TEXT)&&info->item.pszText)wcsncpy_s(info->item.pszText,static_cast<std::size_t>(info->item.cchTextMax),cell(app.view[row],info->item.iSubItem).c_str(),_TRUNCATE);return 0;}
  }
  break;}
 case WM_COMMAND:{
  const int id=LOWORD(a);
  if(HIWORD(a)!=BN_CLICKED)return 0;
  if(id==idPreset){graphChoices();return 0;}
  if(app.reduced&&id==idDevice+1)return 0;
  if(id>=idChip&&id<idChip+static_cast<int>(app.chips.size())){
   const auto i=static_cast<std::size_t>(id-idChip);
   if(i<app.picked.size()){app.preset=Preset::Custom;app.picked.erase(app.picked.begin()+static_cast<std::ptrdiff_t>(i));app.timelineX=-1;refresh();if(!app.picked.empty())SetFocus(app.chips[0]);else SetFocus(app.list);}
   return 0;
  }
  if(id>=idDevice&&id<idDevice+static_cast<int>(app.devices.size())){
   app.device=id-idDevice;ui::choose(app.devices.data(),static_cast<int>(app.devices.size()),app.device);
   ListView_SetItemState(app.list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);rebuildView();layout();
   if(!app.view.empty())ListView_EnsureVisible(app.list,0,FALSE);return 0;
  }
  if(id==idPause)setPaused(!app.paused);
  else if(id==idReset){app.board.reset();refresh();say(L"Min, max and average start again from now",5000);status();}
  else if(id==idPawn)askPawn();
  else if(id==idSave)saveReport();
  else if(id==idLog){
   if(app.csvFile!=INVALID_HANDLE_VALUE
#ifdef FIXMERE_SENSORS_PREVIEW
      ||app.csvPreview
#endif
   ){stopLog();refresh();}else startLog();
  }
  else if(id==idClose)SendMessageW(w,WM_CLOSE,0,0);
  return 0;}
 case WM_TIMER:pawnDone();status();return 0;
 case WM_CLOSE:if(app.installing){say(L"Wait for the PawnIO install to finish");status();return 0;}break;
 case WM_DESTROY:{KillTimer(w,1);stopWorker();stopLog();
  if(app.installer.joinable())app.installer.join();
  // The marker, not this process, remembers that PawnIO must go: Windows may have ended the Sensors that installed it.
  // Keep the gate held across the cleanup call. Its internal acquisition is recursive on this thread.
  if(!app.preview){pawnio::Gate gate;if(gate.acquire(0)==WAIT_OBJECT_0)pawnio::removeIfOurs(app.pawnFolder);}

  if(app.rows)ImageList_Destroy(app.rows);ui::clearCards(w);PostQuitMessage(0);return 0;}
 }
 return DefWindowProcW(w,m,a,b);}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int){
 ui::awareness();INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};InitCommonControlsEx(&common);
#ifdef FIXMERE_SENSORS_PREVIEW
 app.preview=true;
 app.storagePreview=wcsstr(GetCommandLineW(),L"--fixture-storage")!=nullptr;
 if(app.storagePreview)app.device=2;
 app.csvPreview=wcsstr(GetCommandLineW(),L"--preview-csv")!=nullptr;
 app.threeSeries=wcsstr(GetCommandLineW(),L"--three-series")!=nullptr; /* captures: the timeline starts with three series */
 app.pinHover=wcsstr(GetCommandLineW(),L"--pin-hover")!=nullptr; /* captures: the timeline's hover sits at 60% */
 if(wcsstr(GetCommandLineW(),L"--open-cores"))app.coresOpen.insert(L"*"); /* captures: every device's cores start open */
#endif
 app.reduced=pe_keyboard::isPE();
 WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=windowProc;cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));cls.lpszClassName=L"Fixmere.Fixmere Sensors";RegisterClassW(&cls);
 HWND w=CreateWindowExW(WS_EX_CONTROLPARENT,cls.lpszClassName,app.preview?L"Fixmere - Sensors (preview, this user's rights)":L"Fixmere - Sensors",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1100,800,nullptr,nullptr,instance,nullptr);
 if(!w)return 1;ui::initialSize(w,1100,800);ShowWindow(w,SW_SHOW);MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){if(!IsDialogMessageW(w,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}return 0;
}
