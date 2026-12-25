#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#include "native_ui.hpp"
#include "grouped_list.hpp"
#include <cmath>
#include "controller.hpp"
#include "layout.hpp"
#include "process_extras.hpp"
#include "process_groups.hpp"
#include "bench_log.hpp"
#include "atomic_text_save.hpp"
#include "report_privacy.hpp"
#include "home_tool_route.hpp"
#include <condition_variable>
#include <mutex>
#include <set>
#include <thread>
namespace processes_ui {
// Optional readers: GPU and network per process, and the trust of a program file. They run on a worker thread.
struct Environment {std::function<bool()> highContrast;std::function<UINT_PTR(HWND)> armTimer;std::function<extras::Reading()> extras;std::function<verdicts::Trust(const std::wstring&)> trust;bool preview=false;std::function<bool(bool)> copyInstead={};std::function<extras::AppLook(const std::wstring&,DWORD)> look={};}; // copyInstead: tests answer the "copy the report instead?" question
inline int memoryBarTone(double share){return share>=0.25?3:share>=0.10?2:0;}
enum RowStatus : unsigned {StatusSuspended=1,StatusUnsigned=2,StatusAttention=4,StatusStale=8,StatusExited=16};
// The Crash history panel: the selected program first when it crashed, then the most often (at most 15 lines).
inline std::wstring crashHistoryText(const std::map<std::wstring,extras::Crashes>& crashes,const std::wstring& selected){
 std::vector<std::pair<int,std::wstring>> order;for(const auto& [program,c]:crashes)order.push_back({c.crashes+c.hangs,program});
 std::stable_sort(order.begin(),order.end(),[&](const auto& a,const auto& b){const bool x=a.second==selected,y=b.second==selected;return x!=y?x:a.first>b.first;});
 std::wstring out;std::size_t shown=0;
 for(const auto& [total,program]:order){
  if(shown++==15){out+=L"And "+std::to_wstring(order.size()-15)+L" more programs. Save report lists them all.\n";break;}
  const auto& c=crashes.at(program);out+=program+L": "+verdicts::crashSummary(c.crashes,c.module,c.hangs)+L"\n";
 }
 return out;
}
inline bool followSelection(bool read,int before,int after,int top,int page){
 return read&&after>=0&&before!=after&&before>=top&&before<top+page;
}
class Window {
 // Up to 15 minutes of each process (the findings read it; the screen draws the last minute), one point per sample;
 // -1 marks a sample that could not be read. The PC series keep the last minute.
 struct Trace {verdicts::Series series;std::deque<float> gpu;std::uint64_t gpuOn=0;std::uint64_t ioBytes=0,ioAt=0,seen=0;float rate=-1.f;int connections=-1,listening=0;std::vector<unsigned short> ports;std::wstring name,path;bool trusted=false,suspended=false;verdicts::Trust trust;extras::AppLook look;std::vector<verdicts::Finding> findings;verdicts::Hangs hangs;};
 HWND window_=nullptr;std::array<HWND,ControlCount> controls_{};std::unique_ptr<Controller> controller_;Environment environment_;std::function<bool(const std::wstring&)> clipboard_;
 bool updating_=false,contrast_=false;ULONGLONG lastTick_=0;DWORD error_=0;HIMAGELIST rows_=nullptr;std::map<std::wstring,HICON> icons_;
 Trace kernel_;
 std::optional<Identity> inspect_;std::wstring inspectMissing_;
 std::wstring FixmereLatency_;
 HWND cellTip_=nullptr;std::wstring tipText_;
 std::map<Identity,Trace> traces_;std::deque<std::uint64_t> pcAt_,pcNetAt_;std::deque<float> pcCpu_,pcMemory_,pcIo_,pcNet_,pcGpu_;bool gpuRead_=false;std::vector<extras::Adapter> adapters_;std::map<std::uint64_t,std::deque<float>> pcGpus_;std::uint64_t busyGpu_=0;int tab_=0;std::vector<std::wstring> actions_;std::wstring message_;ULONGLONG messageUntil_=0;
 std::thread worker_;std::mutex lock_;std::condition_variable wake_;bool stop_=false,readingArrived_=false;extras::Reading reading_;std::map<std::wstring,std::pair<verdicts::Trust,extras::AppLook>> trusts_;std::vector<std::pair<std::wstring,DWORD>> pending_;std::set<std::wstring> asked_;std::uint64_t lastSample_=0;double largestIo_=1.0;
 bool details_=false,exited_=false,path_=false;Fit fit_;verdicts::Answer answer_;std::optional<Identity> hung_,busiest_,first_;
 // Programs (by lower-case path) running at the last sample, and when each started while none of it was running (last 10 minutes).
 std::set<std::wstring> alive_;std::map<std::wstring,std::deque<std::uint64_t>> starts_;const unsigned cores_=std::thread::hardware_concurrency();
 // The whole PC over the last few minutes for memory and disk pressure, and what it found (with the programs named).
 verdicts::Pc pc_;std::vector<verdicts::PcFinding> pcFindings_;bool pressureRead_=false;
 // The Application log's crash history by program file name, for the findings and the report.
 bool crashesRead_=false,extrasArrived_=false;std::map<std::wstring,extras::Crashes> crashes_;
 // What the sections of All processes are built from: processes with a visible window, and the services each process hosts.
 std::set<DWORD> windowed_;std::map<DWORD,std::wstring> services_;
 bool searchLayout_=false; // the layout in use was made for search results
 static constexpr int Base=200;static constexpr UINT Timer=1;
 // List columns as shown, and the controller column each one reads (-1: drawn here from the traces).
 static constexpr int source[ColumnCount]={0,1,2,3,-1,-1,4,6};
 struct Look {std::wstring label;int level;std::wstring pill;}; /* pill: the one thing the list shows; label: all of it */
 SearchScope findScope()const{
  const auto selected=SendMessageW(controls_[FindScope],CB_GETCURSEL,0,0);
  return selected>=0&&selected<5?static_cast<SearchScope>(selected):SearchScope::Processes;
 }
 void queryChanged(){
  controller_->clearSearch();
  controller_->filter(findScope()==SearchScope::Processes?text(controls_[Filter]):L"");
 }
 static std::wstring text(HWND w){const int n=GetWindowTextLengthW(w);std::wstring out(static_cast<std::size_t>(n)+1,L'\0');GetWindowTextW(w,out.data(),n+1);out.resize(static_cast<std::size_t>(n));return out;}
 static std::wstring size(double bytes){return verdicts::memoryLabel(bytes);}
 static std::wstring rate(double bytes){
  static constexpr const wchar_t* units[]={L"KB/s",L"MB/s",L"GB/s",L"TB/s",L"PB/s",L"EB/s"};
  std::size_t unit=0;double value=bytes/1000.0;
  while(value>=999.95&&unit+1<std::size(units)){value/=1000.0;++unit;}
  wchar_t text[32];swprintf_s(text,L"%.1f %s",value,units[unit]);return text;
 }
 static std::wstring percent(double value){wchar_t t[16];swprintf_s(t,L"%.1f%%",value);return t;}
 static int cpuLevel(double value){return value>=85.0?3:value>=50.0?2:-1;}
 static std::optional<std::uint64_t> memory(const Display& d){if(d.entry.memory.state==Knowledge::Known&&d.entry.memory.value)return d.entry.memory.value->workingSet;return {};}
 template<class... Values> static void trim(std::deque<std::uint64_t>& at,std::uint64_t span,Values&... values){
  while(at.size()>1&&at.back()-at.front()>span){at.pop_front();(values.pop_front(),...);}
 }
 std::uint64_t gap()const{return verdicts::gapLimit(controller_->cadence());}
 double peak(const std::deque<std::uint64_t>& at,const std::deque<float>& q,double floor)const{
  return at.empty()?floor:verdicts::peak(at,q,std::max(lastSample_,at.back()),floor);
 }
 sections::Facts facts(const Display& d)const{sections::Facts f;f.pid=d.entry.pid;f.name=d.entry.snapshotName;if(d.entry.image.state==Knowledge::Known&&d.entry.image.value)f.path=*d.entry.image.value;f.window=windowed_.count(f.pid)>0;f.service=services_.count(f.pid)>0;
  if(const auto* t=trace(d);t&&t->trusted&&t->path==f.path&&t->trust.state==verdicts::Signed::Signed){
   const auto publisher=verdicts::lower(t->trust.publisher);
   f.microsoft=publisher==L"microsoft corporation"||publisher==L"microsoft windows"||publisher==L"microsoft windows publisher"||publisher==L"microsoft";
  }
  return f;}
 // A folded program: the first line of several processes of one program; it shows their sums.
 static bool folded(const Line* l){return l&&l->d&&l->depth==0&&l->members.size()>1;}
 std::wstring groupSummary(const Line& l)const{
  const auto attention=std::count_if(l.members.begin(),l.members.end(),[this](const Display* member){return needsAttention(*member);});
  return verdicts::groupSummary(sections::name(static_cast<sections::Group>(l.group)),l.members.size(),l.memory,static_cast<std::size_t>(attention));
 }
 std::optional<double> ioSum(const Line& l)const{std::optional<double> sum;for(const auto* d:l.members)if(const auto* t=trace(*d);t&&t->rate>=0.f)sum=sum.value_or(0.0)+t->rate;return sum;}
 bool needsAttention(const Display& d)const{  const auto* t=trace(d);return t&&!d.exited&&!d.stale&&!t->findings.empty();
 }
 const Trace* trace(const Display& d)const{if(d.entry.pid==4&&(d.entry.identity.state!=Knowledge::Known||!d.entry.identity.value))return &kernel_;if(d.entry.identity.state!=Knowledge::Known||!d.entry.identity.value)return nullptr;const auto found=traces_.find(*d.entry.identity.value);return found==traces_.end()?nullptr:&found->second;}
 void addStatus(verdicts::StatusChip& chip,unsigned& flags,const Display& d)const{
  if(d.exited)flags|=StatusExited;
  if(d.stale)flags|=StatusStale;
  if(d.exited||d.stale)return;
  if(const auto* t=trace(d)){
   if(t->trust.state==verdicts::Signed::Unsigned)flags|=StatusUnsigned;
   if(t->suspended){flags|=StatusSuspended;chip.add({2,L"Suspended",L""});}
   if(!t->findings.empty())flags|=StatusAttention;
   for(const auto& finding:t->findings)chip.add(finding);
  }
 }
 Look rowLook(const Display& d,const Line* line=nullptr)const{
  verdicts::StatusChip chip;
  unsigned flags=0;
  if(folded(line))for(const auto* member:line->members)addStatus(chip,flags,*member);
  else addStatus(chip,flags,d);
  std::wstring label=chip.label();
  const auto add=[&](const wchar_t* name){if(!label.empty())label+=L" · ";label+=name;};
  if(flags&StatusSuspended&&chip.tag!=L"Suspended")add(L"Suspended");
  if(flags&StatusUnsigned&&chip.tag.rfind(L"Unsigned",0)!=0)add(L"Unsigned");
  if(flags&StatusAttention)add(L"Needs attention");
  if(flags&StatusStale)add(L"Old reading");
  if(flags&StatusExited)add(L"Exited");
  const auto pill=verdicts::rowWord(chip.tag,folded(line),(flags&StatusExited)!=0,(flags&StatusStale)!=0,(flags&StatusUnsigned)!=0);
  return {label,chip.level,pill};
 }
 void work(){
  ULONGLONG last=0;std::unique_lock<std::mutex> guard(lock_);
  while(!stop_){std::vector<std::pair<std::wstring,DWORD>> paths;paths.swap(pending_);guard.unlock();extras::Reading reading;bool fresh=false;std::vector<std::pair<std::wstring,std::pair<verdicts::Trust,extras::AppLook>>> done;
   try{if(environment_.extras&&GetTickCount64()-last>=900){reading=environment_.extras();fresh=true;last=GetTickCount64();}}catch(...){}
   for(const auto& p:paths){
    if(stopping())break;
    verdicts::Trust trust;extras::AppLook look;
    try{trust=environment_.trust(p.first);}catch(...){}
    try{if(environment_.look)look=environment_.look(p.first,p.second);}catch(...){}
    done.push_back({verdicts::lower(p.first),{std::move(trust),std::move(look)}});
   }
   guard.lock();if(fresh){reading_=std::move(reading);readingArrived_=true;}for(auto& d:done)trusts_[d.first]=d.second;wake_.wait_for(guard,std::chrono::milliseconds(1000),[&]{return stop_||!pending_.empty();});}
 }
 bool stopping(){std::lock_guard<std::mutex> guard(lock_);return stop_;}
 void signalStop(){{std::lock_guard<std::mutex> guard(lock_);stop_=true;}wake_.notify_all();} // later signature lookups do not start; the one in progress finishes
 void stopWorker(){signalStop();if(worker_.joinable())worker_.join();}
 // One point per new sample for every process and for the PC; rates come from the difference between samples.
 bool record(){
  const auto now=controller_->sampledAt();if(!now||now==lastSample_)return false;
  const bool contiguous=lastSample_&&now-lastSample_<=gap();lastSample_=now;double total=0.0;bool any=false;
  // A program counts a start when it runs now but did not at the last sample; the first sample only sets the baseline.
  // Programs in the Windows folder are left out: its helpers (conhost, rundll32, WerFault) start and end all day by design.
  {std::set<std::wstring> alive;controller_->eachRow([&](const Display& d){if(!d.exited&&!d.stale&&d.entry.image.state==Knowledge::Known&&d.entry.image.value&&!d.entry.image.value->empty())alive.insert(verdicts::lower(*d.entry.image.value));});
   if(contiguous)for(const auto& p:alive)if(!alive_.count(p)&&p.find(L":\\windows\\")==std::wstring::npos)starts_[p].push_back(now);
   for(auto i=starts_.begin();i!=starts_.end();){while(!i->second.empty()&&now-i->second.front()>10*verdicts::Minute)i->second.pop_front();if(i->second.empty())i=starts_.erase(i);else ++i;}alive_.swap(alive);}
  extras::Reading reading;decltype(trusts_) trusts;{std::lock_guard<std::mutex> guard(lock_);reading=reading_;trusts=trusts_;extrasArrived_=readingArrived_;}gpuRead_=reading.gpuRead;bool asked=false;
  if(reading.windowsRead){windowed_.clear();for(const auto& pair:reading.windows)windowed_.insert(pair.first);}if(reading.servicesRead)services_=reading.services;
 
  kernel_.name=L"System";kernel_.findings.clear();
  if(const auto count=reading.counts.find(4);count!=reading.counts.end()){
   verdicts::Series sample;sample.handles={static_cast<float>(count->second.handles)};
   verdicts::Context context;context.pid=4;
   kernel_.findings=verdicts::assess(sample,{},L"",L"System",context);
  }
  if(reading.gpuRead)adapters_=reading.adapters;const auto loads=extras::gpuLoads(reading);const auto busyGpu=extras::busiestGpu(loads);if(reading.gpuRead)busyGpu_=busyGpu.first;
  controller_->eachRow([&](const Display& d){
   if(d.exited||d.stale||d.entry.identity.state!=Knowledge::Known||!d.entry.identity.value)return;auto& t=traces_[*d.entry.identity.value];auto& s=t.series;
   s.at.push_back(now);s.cadence.push_back(controller_->cadence());s.cpu.push_back(d.cpu&&contiguous?static_cast<float>(*d.cpu):-1.f);const auto m=memory(d);s.memory.push_back(m?static_cast<float>(static_cast<double>(*m)/1048576.0):-1.f);
   float value=-1.f;if(d.entry.io.state==Knowledge::Known&&d.entry.io.value){const auto bytes=d.entry.io.value->readBytes+d.entry.io.value->writeBytes;if(t.ioAt&&now>t.ioAt&&now-t.ioAt<=gap()&&bytes>=t.ioBytes){value=static_cast<float>(static_cast<double>(bytes-t.ioBytes)*1000.0/static_cast<double>(now-t.ioAt));total+=value;any=true;}t.ioBytes=bytes;t.ioAt=now;}else t.ioAt=0;
   t.rate=value;s.io.push_back(value);const auto g=extras::programGpu(reading,d.entry.pid);t.gpu.push_back(reading.gpuRead?static_cast<float>(g.second):-1.f);if(g.second>0.0)t.gpuOn=g.first;
   const auto c=reading.counts.find(d.entry.pid);const extras::Counts counts=c==reading.counts.end()?extras::Counts{}:c->second;
   s.handles.push_back(static_cast<float>(counts.handles));s.gdi.push_back(static_cast<float>(counts.gdi));s.user.push_back(static_cast<float>(counts.user));s.privateMB.push_back(static_cast<float>(counts.privateMB));
   const auto shown=reading.windows.find(d.entry.pid);t.hangs.add(now,reading.windowsRead&&shown!=reading.windows.end()&&shown->second,gap());
   const auto n=reading.net.find(d.entry.pid);t.connections=reading.netRead?(n==reading.net.end()?0:n->second.established):-1;t.listening=n==reading.net.end()?0:n->second.listening;t.ports=n==reading.net.end()?std::vector<unsigned short>{}:n->second.ports;
   trim(s.at,15*verdicts::Minute,s.cadence,s.cpu,s.memory,s.io,t.gpu,s.handles,s.gdi,s.user,s.privateMB);
   t.name=d.entry.snapshotName;t.suspended=reading.suspended.count(d.entry.pid)!=0;
   const auto path=d.entry.image.state==Knowledge::Known&&d.entry.image.value?*d.entry.image.value:std::wstring();
   if(t.path!=path){t.path=path;t.trusted=false;t.trust={};t.look={};}
   if(!t.path.empty()&&!t.trusted){
    const auto key=verdicts::lower(t.path);const auto found=trusts.find(key);
    if(found!=trusts.end()){t.trust=found->second.first;t.look=found->second.second;t.trusted=true;}
    else if(environment_.trust&&asked_.insert(key).second){std::lock_guard<std::mutex> guard(lock_);pending_.push_back({t.path,d.entry.pid});asked=true;}
   }
   verdicts::Context context{cores_,0,t.connections,t.listening,-1.0,controller_->cadence()};if(!t.path.empty()){const auto found=starts_.find(verdicts::lower(t.path));if(found!=starts_.end())context.starts=found->second.size();}
   const auto gpu=verdicts::window(s.at,t.gpu,verdicts::Minute,context.cadence,&s.cadence);if(gpu.covered>=0.8)context.gpu=gpu.mean;context.hangs=t.hangs;context.pid=d.entry.pid;
   if(const auto crashed=reading.crashes.find(verdicts::lower(t.path.empty()?t.name:t.path.substr(t.path.find_last_of(L"\\/")+1)));crashed!=reading.crashes.end()){context.crashes=crashed->second.crashes;context.closedHung=crashed->second.hangs;context.crashModule=crashed->second.module;}
   t.findings=verdicts::assess(s,t.trust,t.trusted?t.path:std::wstring(),t.name,context);t.seen=now;});
  if(asked)wake_.notify_one();
  for(auto i=traces_.begin();i!=traces_.end();)if(now-i->second.seen>120000)i=traces_.erase(i);else ++i;
  pcAt_.push_back(now);
  pcGpu_.push_back(reading.gpuRead?static_cast<float>(busyGpu.second):-1.f);
  const auto& system=controller_->system();pcCpu_.push_back(contiguous&&Controller::known(system.cpu)?static_cast<float>(*system.cpu.value):-1.f);
  const bool memoryKnown=Controller::known(system.physicalUsed)&&Controller::known(system.physicalTotal)&&*system.physicalTotal.value>0;
  pcMemory_.push_back(memoryKnown?static_cast<float>(100.0*static_cast<double>(*system.physicalUsed.value)/static_cast<double>(*system.physicalTotal.value)):-1.f);
  pcIo_.push_back(any?static_cast<float>(total):-1.f);{const auto points=pcAt_.size();if(reading.gpuRead)for(auto i=pcGpus_.begin();i!=pcGpus_.end();)i=loads.count(i->first)?std::next(i):pcGpus_.erase(i);
   if(reading.gpuRead)for(const auto& load:loads)pcGpus_[load.first];
   for(auto& [id,q]:pcGpus_){while(q.size()+1<points)q.push_front(-1.f);const auto now_=loads.find(id);q.push_back(reading.gpuRead&&now_!=loads.end()?static_cast<float>(now_->second):-1.f);}}
  trim(pcAt_,verdicts::Minute,pcCpu_,pcMemory_,pcIo_,pcGpu_);for(auto& [id,q]:pcGpus_)while(q.size()>pcAt_.size())q.pop_front();
  const bool commitKnown=Controller::known(system.commitUsed)&&Controller::known(system.commitLimit)&&*system.commitLimit.value>0;
  pc_.at.push_back(now);pc_.cadence.push_back(controller_->cadence());pc_.memory.push_back(pcMemory_.back());
  pc_.commit.push_back(commitKnown?static_cast<float>(100.0*static_cast<double>(*system.commitUsed.value)/static_cast<double>(*system.commitLimit.value)):-1.f);
  pc_.pagesIn.push_back(static_cast<float>(reading.pressure.pagesIn));pc_.diskBusy.push_back(static_cast<float>(reading.pressure.diskBusy));pc_.diskMs.push_back(static_cast<float>(reading.pressure.diskMs));
  trim(pc_.at,3*verdicts::Minute,pc_.cadence,pc_.memory,pc_.commit,pc_.pagesIn,pc_.diskBusy,pc_.diskMs);
  pressureRead_=reading.pressure.pagesIn>=0.0||reading.pressure.diskBusy>=0.0;crashesRead_=reading.crashesRead;crashes_=std::move(reading.crashes);pcFindings_=verdicts::assessPc(pc_,controller_->cadence());
  // Name the three programs using the most private memory (memory findings) or the most disk I/O now (disk findings).
  for(auto& f:pcFindings_){std::vector<std::pair<double,std::wstring>> top;
   for(const auto& [id,t]:traces_){if(t.seen!=now)continue;const double v=f.kind==1?static_cast<double>(verdicts::latest(t.series.privateMB)):static_cast<double>(t.rate);if(v>0.0)top.push_back({v,t.name});}
   std::sort(top.begin(),top.end(),[](const auto& a,const auto& b){return a.first>b.first;});
   for(std::size_t i=0;i<top.size()&&i<3;++i)f.finding.reason+=(i?L", ":L". Most: ")+top[i].second+L" ("+(f.kind==1?verdicts::number(top[i].first)+L" MB":rate(top[i].first))+L")";}
  const auto& graphs=controller_->graphs();const auto* point=graphs.empty()?nullptr:&graphs.back();
  const float network=point&&point->at==now&&point->networkRx&&point->networkTx?static_cast<float>(*point->networkRx+*point->networkTx):-1.f;
  const auto netAt=std::max(now,system.network.at);
  if(pcNetAt_.empty()||netAt>pcNetAt_.back()){pcNetAt_.push_back(netAt);pcNet_.push_back(network);trim(pcNetAt_,verdicts::Minute,pcNet_);}
  return true;
 }
 std::wstring title(const Display& d)const{
  const auto* t=trace(d);if(!t||!t->trusted)return d.entry.snapshotName;
  return verdicts::friendlyName(d.entry.snapshotName,t->look.name,t->look.store||t->trust.state==verdicts::Signed::Signed||t->trust.state==verdicts::Signed::Fixmere);
 }
 HICON icon(const Display& d){
  if(const auto* t=trace(d);t&&t->look.icon)return t->look.icon.get();
  if(d.entry.image.state!=Knowledge::Known||!d.entry.image.value||d.entry.image.value->empty())return nullptr;
  const auto& path=*d.entry.image.value;const auto found=icons_.find(path);if(found!=icons_.end())return found->second;if(icons_.size()>=4096)return nullptr;
  SHFILEINFOW info{};HICON h=SHGetFileInfoW(path.c_str(),0,&info,sizeof(info),SHGFI_ICON|SHGFI_LARGEICON)?info.hIcon:nullptr;icons_[path]=h;return h;
 }
 // The process icon, or an app glyph on a soft tile when Windows gives none (no path, access denied, preview data).
 void drawIcon(HDC dc,RECT box,const Display* d,int glyphSize){
  if(HICON h=d?icon(*d):nullptr){const int s=std::min(box.right-box.left,box.bottom-box.top);DrawIconEx(dc,box.left+(box.right-box.left-s)/2,box.top+(box.bottom-box.top-s)/2,h,s,s,0,nullptr,DI_NORMAL);return;}
  ui::roundRect(dc,box,ui::d(glyphSize>14?8:4),ui::tintAccent(),CLR_NONE);ui::glyph(dc,box,0xECAA,ui::accent,glyphSize);
 }
 static void meter(HDC dc,RECT r,double fraction,COLORREF fill,int minimum=0,COLORREF track=CLR_INVALID){
  if(r.right<=r.left||r.bottom<=r.top)return;
  const LONG h=r.bottom-r.top;
  ui::roundRect(dc,r,h/2,track==CLR_INVALID?ui::tintFill():track,CLR_NONE);
  if(fraction<=0.0)return;
  RECT f=r;f.right=f.left+std::min(r.right-r.left,std::max(std::max(h,static_cast<LONG>(minimum)),static_cast<LONG>((r.right-r.left)*std::min(fraction,1.0))));
  ui::roundRect(dc,f,h/2,fill,CLR_NONE);
 }
 static COLORREF strongTone(int level){COLORREF tint,strong;ui::tone(std::max(level,0),tint,strong);return level<0?ui::accent:strong;}
 static COLORREF tintTone(int level){COLORREF tint,strong;ui::tone(std::max(level,0),tint,strong);return level<0?ui::tintAccent():tint;}
 // A line over the last minute; unread points break the line. With a fill colour the area under it is tinted.
 void spark(HDC dc,RECT r,const std::deque<std::uint64_t>& at,const std::deque<float>& q,double top,COLORREF colour,COLORREF fill=CLR_INVALID){
  if(q.empty()||q.size()!=at.size()||top<=0.0||r.right<=r.left||r.bottom<=r.top)return;
  if(peak(at,q,0.0)==0.0)return;
  const auto end=std::max(lastSample_,at.back()),limit=gap();
 const int width=std::max(1,static_cast<int>(r.right-r.left)-1),height=std::max(1,static_cast<int>(r.bottom-r.top)-2),stroke=std::max(1,ui::d(1)+ui::d(1)/2);
  // Anti-aliased through GDI+ when it is present; plain GDI lines on WinPE without gdiplus.dll.
  auto& g=ui::gdip();void* graphics=nullptr;const bool smooth=g.ok&&g.DrawLinesI&&g.FillPolygonI&&g.FromHDC(dc,&graphics)==0;void* gpen=nullptr;void* gbrush=nullptr;
  if(smooth){g.Smoothing(graphics,4);g.Pen(ui::argb(colour),static_cast<float>(stroke),2,&gpen);if(fill!=CLR_INVALID)g.SolidFill(ui::argb(fill),&gbrush);}
  const auto duration=verdicts::Minute;
  const auto first=verdicts::since(at,end,duration);std::vector<POINT> run;HPEN pen=smooth?nullptr:CreatePen(PS_SOLID,stroke,colour);HBRUSH brush=smooth||fill==CLR_INVALID?nullptr:CreateSolidBrush(fill);HGDIOBJ oldPen=pen?SelectObject(dc,pen):nullptr;
  const auto flush=[&]{if(run.size()>=2){std::vector<POINT> area=run;area.push_back({run.back().x,r.bottom-1});area.push_back({run.front().x,r.bottom-1});
    if(smooth){if(gbrush)g.FillPolygonI(graphics,gbrush,area.data(),static_cast<int>(area.size()),0);if(gpen)g.DrawLinesI(graphics,gpen,run.data(),static_cast<int>(run.size()));}
    else{if(brush){auto oldBrush=SelectObject(dc,brush);SelectObject(dc,GetStockObject(NULL_PEN));Polygon(dc,area.data(),static_cast<int>(area.size()));SelectObject(dc,pen);SelectObject(dc,oldBrush);}Polyline(dc,run.data(),static_cast<int>(run.size()));}}
   else if(!run.empty())SetPixelV(dc,run.front().x,run.front().y,colour);
   run.clear();};
  for(std::size_t i=first;i<q.size();++i){
   if(i>first&&at[i]-at[i-1]>limit)flush();
   if(q[i]<0.f){flush();continue;}
   const auto x=r.left+width-static_cast<int>((end-at[i])*static_cast<std::uint64_t>(width)/duration);
   run.push_back({x,r.top+1+height-static_cast<int>(std::clamp(q[i]/top,0.0,1.0)*height)});
  }
  flush();if(smooth){if(gpen)g.DeletePen(gpen);if(gbrush)g.DeleteBrush(gbrush);g.DeleteGraphics(graphics);}else{SelectObject(dc,oldPen);DeleteObject(pen);if(brush)DeleteObject(brush);}
 }
 static std::optional<float> latest(const std::deque<float>& q){if(q.empty()||q.back()<0.f)return {};return q.back();}
 HMENU id(Control c)const{return reinterpret_cast<HMENU>(static_cast<INT_PTR>(Base+c));}
 HWND keep(Control c,HWND w){if(!w)throw std::bad_alloc{};controls_[c]=w;return w;}
 HWND child(Control c,const wchar_t* type,const wchar_t* label,DWORD style){
  auto w=keep(c,CreateWindowExW(0,type,label,WS_CHILD|WS_VISIBLE|style,0,0,1,1,window_,id(c),GetModuleHandleW(nullptr),nullptr));
  SendMessageW(w,WM_SETFONT,reinterpret_cast<WPARAM>(ui::body),FALSE);return w;
 }
 HWND label(Control c,const wchar_t* value,HFONT font=nullptr){return keep(c,ui::text(window_,value,Base+c,font,SS_CENTERIMAGE|SS_ENDELLIPSIS));}
 HWND button(Control c,const wchar_t* value){return keep(c,ui::button(window_,value,Base+c));}
 HWND dropdown(Control c,const wchar_t* name,std::initializer_list<const wchar_t*> items){
  auto w=child(c,WC_COMBOBOXW,name,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);
  for(auto item:items)SendMessageW(w,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(item));
  SendMessageW(w,CB_SETCURSEL,0,0);ui::dropdown(w);return w;
 }
 // High contrast comes from the system unless a test injects it; native_ui then draws the system colours.
 void contrast(){contrast_=environment_.highContrast?environment_.highContrast():ui::highContrast;
  if(contrast_&&!ui::highContrast){ui::highContrast=true;ui::ink=ui::muted=GetSysColor(COLOR_WINDOWTEXT);ui::accent=GetSysColor(COLOR_HIGHLIGHT);ui::ground=ui::white=GetSysColor(COLOR_WINDOW);}
  if(IsWindow(ui::brandControl))ui::symbolSize(ui::brandControl,28);
  for(auto c:{PaneCombo,FindScope})SendMessageW(controls_[c],CB_SETITEMHEIGHT,WPARAM(-1),ui::d(22));
  ListView_SetBkColor(controls_[Entries],ui::white);ListView_SetTextBkColor(controls_[Entries],ui::white);ListView_SetTextColor(controls_[Entries],ui::ink);
  auto rows=ImageList_Create(1,ui::d(rowHeight),ILC_COLOR32,1,0);ListView_SetImageList(controls_[Entries],rows,LVSIL_SMALL);if(rows_)ImageList_Destroy(rows_);rows_=rows;
 }
 // A low, narrow window has no panel, so there the details stand where the list was, and Find now becomes Back.
 bool detailsInList()const{return fit_.details&&!(GetWindowLongPtrW(controls_[Entries],GWL_STYLE)&WS_VISIBLE);}
 // The arrow in the header of the column the list is sorted by; the ranked views have their own order and carry none.
 void sortMark(){const HWND header=ListView_GetHeader(controls_[Entries]);for(int c=0;c<ColumnCount;++c){
  const int mark=(tab_==0||tab_>AttentionView)&&source[c]==static_cast<int>(controller_->sorted())?controller_->ascending()?HDF_SORTUP:HDF_SORTDOWN:0;
  HDITEMW item{};item.mask=HDI_FORMAT;if(!Header_GetItem(header,c,&item)||(item.fmt&(HDF_SORTUP|HDF_SORTDOWN))==mark)continue;
  item.fmt=(item.fmt&~(HDF_SORTUP|HDF_SORTDOWN))|mark;Header_SetItem(header,c,&item);}}
 bool showingDetails()const{return details_||controller_->showingSearch();}
 void setText(int c,const std::wstring& value){if(text(controls_[c])!=value){SetWindowTextW(controls_[c],value.c_str());InvalidateRect(controls_[c],nullptr,FALSE);}}
 void findButton(){const bool back=controller_->showingSearch()||detailsInList();setText(FindRun,back?L"Back":L"Find now");
  EnableWindow(controls_[FindRun],back||(controller_->canSearch()&&!text(controls_[Filter]).empty()));}
 // What the texts and the state ask of the layout now; the layout runs again only when this changes.
 Fit fit()const{
  Fit f;f.title=ui::labelWidth(controls_[Heading]);
  for(std::size_t i=0;i<f.tabs.size();++i)f.tabs[i]=MulDiv(ui::textPx(window_,ui::body,text(controls_[listTabs[i]]).c_str()),96,static_cast<int>(ui::dpi))+26;
  f.details=showingDetails();f.find=findScope()!=SearchScope::Processes||controller_->showingSearch();
  const auto* d=controller_->current();f.chosen=d!=nullptr;f.findings=d?needsAttention(*d):!pcFindings_.empty();
  return f;
 }
 static bool same(const Fit& a,const Fit& b){return a.title==b.title&&a.tabs==b.tabs&&a.find==b.find&&a.details==b.details&&a.chosen==b.chosen&&a.findings==b.findings;}
 void layout(){
  RECT r{};GetClientRect(window_,&r);const int dpi=static_cast<int>(ui::dpi);fit_=fit();
  const auto s=surface(MulDiv(r.right,96,dpi),MulDiv(r.bottom,96,dpi),fit_);
  for(int i=0;i<ControlCount;++i){const auto& b=s.boxes[static_cast<std::size_t>(i)];ShowWindow(controls_[i],b.shown&&i!=Cancel?SW_SHOWNA:SW_HIDE);
   if(b.shown)ui::place(controls_[i],b.x,b.y,b.w,i==PaneCombo||i==FindScope?240:b.h);}
  if(IsWindow(ui::brandControl)){ShowWindow(ui::brandControl,SW_SHOWNA);ui::place(ui::brandControl,16,11,30,30);}
  ui::clearCards(window_);ui::card(window_,s.listCard.x,s.listCard.y,s.listCard.w,s.listCard.h);if(s.railCard.shown)ui::card(window_,s.railCard.x,s.railCard.y,s.railCard.w,s.railCard.h);
  const auto list=controls_[Entries];
  RECT bounds{};GetWindowRect(list,&bounds);
  const auto widths=processColumns(bounds.right-bounds.left-ui::scrollbarWidth(list)-2,dpi,ui::textPx(list,ui::body,ioWidthSample),path_);
  for(int i=0;i<ColumnCount;++i)ListView_SetColumnWidth(list,i,widths[i]);
  waiting();ui::laidOut(window_);
 }
 // Cancel shows only while a search or an End request can be stopped; the reads every second never flash it.
 void waiting(){ShowWindow(controls_[Cancel],controller_->waiting()&&!controller_->closing()?SW_SHOWNA:SW_HIDE);}
 void render(){if(!window_)return;updating_=true;struct Guard{bool& flag;~Guard(){flag=false;}} guard{updating_};
  const bool read=record();if(read||tab_==AttentionView)controller_->updateView();if(read)summarize();
  const bool inspect=read&&inspect_.has_value();
  const bool selectedProcess=inspect&&controller_->selectIdentity(*inspect_);
  // The note stays until the technician selects something, so a process that ended before Fixmere Monitor read it is not just a flash.
  if(inspect&&!selectedProcess)inspectMissing_=L"Process "+std::to_wstring(inspect_->pid)+L" from Fixmere Latency has ended or changed, so Fixmere Monitor cannot show it.\r\n\r\n";
  if(inspect)inspect_.reset();
  largestIo_=1.0;
  for(std::size_t i=0;i<controller_->lines();++i)if(const auto* l=controller_->line(i);folded(l)){if(const auto io=ioSum(*l))largestIo_=std::max(largestIo_,*io);}
  else if(const auto* d=controller_->row(i)){if(const auto* t=trace(*d))largestIo_=std::max(largestIo_,static_cast<double>(t->rate));}
  const auto list=controls_[Entries];const auto count=static_cast<int>(controller_->lines());
  const int before=ListView_GetNextItem(list,-1,LVNI_SELECTED);
  const int first=ListView_GetTopIndex(list),page=ListView_GetCountPerPage(list);
  if(ListView_GetItemCount(list)!=count)ListView_SetItemCountEx(list,count,LVSICF_NOSCROLL|LVSICF_NOINVALIDATEALL);
  grouped::refreshEmpty(list);
  const auto selection=controller_->selectedRow();const auto selected=selection?static_cast<int>(*selection):-1;
  if(ListView_GetNextItem(list,-1,LVNI_SELECTED)!=selected||ListView_GetNextItem(list,-1,LVNI_FOCUSED)!=selected){
   ListView_SetItemState(list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
   if(selected>=0)ListView_SetItemState(list,selected,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
  }
  if((selectedProcess&&selected>=0)||followSelection(read,before,selected,first,page))ListView_EnsureVisible(list,selected,FALSE);
  std::wstring prefix;if(!controller_->showingSearch())if(const auto* d=controller_->current())if(const auto* t=trace(*d);t&&needsAttention(*d)){prefix=L"Needs attention\r\n";for(const auto& finding:t->findings)prefix+=L"•  "+finding.reason+L"\r\n";prefix+=L"\r\n";}
  if(!controller_->showingSearch()){
   if(const auto* d=controller_->current()){
    const auto selectedRow=controller_->selectedRow();
    const auto look=rowLook(*d,selectedRow?controller_->line(*selectedRow):nullptr);
    if(!look.label.empty())prefix=L"Status: "+look.label+L"\r\n\r\n"+prefix;
   }
   if(const auto* path=selectedPath();path&&(!controller_->selected()||controller_->pane()!=Pane::Details))prefix+=L"Path: "+*path+L"\r\n\r\n";
   if(!controller_->current()&&!pcFindings_.empty()){
    prefix+=L"This PC\r\n";
    for(const auto& finding:pcFindings_)prefix+=L"•  "+finding.finding.reason+L"\r\n";
    prefix+=L"\r\n";
   }
  }
  if(controller_->current())inspectMissing_.clear();
  prefix=inspectMissing_+prefix;
  const auto detail=prefix+(controller_->selected()||controller_->showingSearch()?controller_->details():controller_->status());if(text(controls_[Details])!=detail)SetWindowTextW(controls_[Details],detail.c_str());
  const auto exits=controller_->history().size();const auto pace=controller_->rate();
  const auto status=std::to_wstring(controller_->count())+(controller_->count()==1?L" process · ":L" processes · ")+(controller_->closing()?L"closing when the current read finishes · ":controller_->busy()?L"reading… · ":pace==Rate::Paused?L"paused, F5 refreshes once · ":L"")+std::to_wstring(exits)+L" ended this session";
  if(auto note=controller_->takeActionNote();!note.empty()){message_=std::move(note);messageUntil_=GetTickCount64()+8000;}
  const auto line=GetTickCount64()<messageUntil_?message_:status;if(text(controls_[Status])!=line)SetWindowTextW(controls_[Status],line.c_str());
  EnableWindow(controls_[OpenFolder],fileExists());EnableWindow(controls_[SaveReport],!controller_->closing());
  EnableWindow(controls_[End],controller_->canEnd());EnableWindow(controls_[EndTree],controller_->canEndTree());
  if(!same(fit(),fit_))layout();setText(ShowDetails,fit_.details?L"Overview":L"Details");sortMark();waiting();
  findButton();for(auto c:{Filter,Options,PaneCombo,Reveal})EnableWindow(controls_[c],!controller_->closing());EnableWindow(controls_[Copy],controller_->hasClipboard()&&(controller_->selected().has_value()||controller_->showingSearch())&&!controller_->closing());
  const wchar_t* reveal=controller_->revealed()?L"Hide values":L"Reveal";if(text(controls_[Reveal])!=reveal){SetWindowTextW(controls_[Reveal],reveal);SetPropW(controls_[Reveal],L"FixmereGlyph",reinterpret_cast<HANDLE>(INT_PTR(controller_->revealed()?0xED1A:0xE890)));InvalidateRect(controls_[Reveal],nullptr,FALSE);}
  for(auto c:{Entries,Chart,Selected,Findings,Notice,AttentionCard})InvalidateRect(controls_[c],nullptr,FALSE);
  for(auto c:resourceCards){EnableWindow(controls_[c],!controller_->closing());InvalidateRect(controls_[c],nullptr,FALSE);}
 }
 // The answer line and the tab counts, once for each new sample.
 void summarize(){
  verdicts::Now now;now.read=pcAt_.size()>1;now.pressure=pressureRead_;now.settled=pc_.at.size()>1&&pc_.at.back()-pc_.at.front()>=2*verdicts::Minute;
  if(!pcFindings_.empty())now.pc=&pcFindings_.front();
  const auto cpu=verdicts::window(pcAt_,pcCpu_,verdicts::Minute,controller_->cadence());if(cpu.covered>=0.8)now.cpuMean=cpu.mean;
  hung_.reset();busiest_.reset();first_.reset();int worst=0;
  controller_->eachRow([&](const Display& d){
   if(d.exited||d.stale)return;const auto id=d.entry.identity.state==Knowledge::Known?d.entry.identity.value:std::optional<Identity>{};
   if(id&&d.entry.pid&&d.cpu&&*d.cpu>now.busiestCpu){now.busiestCpu=*d.cpu;now.busiest=title(d);busiest_=id;}
   if(!needsAttention(d))return;const auto* t=trace(d);++now.attention;
   if(t->findings.front().level>worst){worst=t->findings.front().level;now.first=title(d);now.firstTag=t->findings.front().tag;first_=id;}
   if(id&&now.hung.empty())for(const auto& f:t->findings)if(f.tag==L"Not responding"){now.hung=title(d);hung_=id;break;}
  });
  answer_=verdicts::answer(now);
  setText(Notice,answer_.title+L". "+answer_.detail);EnableWindow(controls_[Notice],answer_.show!=verdicts::Show::Nothing&&!controller_->closing());
  const auto n=controller_->sectionCounts();const auto count=[&](sections::Group g){return n[static_cast<std::size_t>(g)];};
  setText(TabAll,L"All "+std::to_wstring(controller_->running()));setText(TabApps,L"Apps "+std::to_wstring(count(sections::Group::Apps)));setText(TabBackground,L"Background "+std::to_wstring(count(sections::Group::Background)));
  setText(TabServices,L"Windows and services "+std::to_wstring(count(sections::Group::Windows)+count(sections::Group::Services)+count(sections::Group::System)));
  setText(AttentionCard,L"Need attention "+std::to_wstring(now.attention));
 }
 // Brings one process into view in All processes, whatever hides it now.
 void showProcess(Identity id){
  if(findScope()==SearchScope::Processes&&!text(controls_[Filter]).empty())SetWindowTextW(controls_[Filter],L"");
  if(tab_)setTab(0);if(!controller_->selectIdentity(id))return;render();
  if(const auto row=controller_->selectedRow())ListView_EnsureVisible(controls_[Entries],static_cast<int>(*row),FALSE);
 }
 void showAnswer(){using verdicts::Show;switch(answer_.show){
  case Show::Cpu:setTab(1);break;case Show::Memory:setTab(2);break;case Show::Disk:setTab(3);break;
  case Show::Attention:setTab(AttentionView);if(first_&&controller_->selectIdentity(*first_))render();break;
  case Show::Hung:if(hung_)showProcess(*hung_);break;case Show::Busiest:if(busiest_)showProcess(*busiest_);break;default:break;}}
 void controls(){
  keep(Heading,ui::canvasText(window_,L"Fixmere Monitor",Base+Heading,ui::section));
  auto filter=child(Filter,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL);ui::field(filter);ui::cue(filter,L"Find a process, PID or path");/* the native sampler does not read the user, so a user search would find nothing */SendMessageW(filter,EM_SETLIMITTEXT,maxSearchQuery,0);
  auto scopes=child(FindScope,WC_COMBOBOXW,L"Find in",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);for(unsigned i=0;i<5;++i)SendMessageW(scopes,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(searchName(static_cast<SearchScope>(i))));SendMessageW(scopes,CB_SETCURSEL,0,0);ui::dropdown(scopes);
  button(FindRun,L"Find now");button(SaveReport,L"Save report");
  keep(Options,ui::glyphButton(window_,L"Options",Base+Options,0xE712,ui::accent,true));SetPropW(controls_[Options],L"FixmereGlyphOutline",(HANDLE)1);
  button(Notice,L"Reading this PC");
  button(TabCpu,L"CPU");button(TabMemory,L"Memory");button(TabDisk,L"Disk I/O");button(TabGpu,L"GPU");button(TabNetwork,L"Network");
  button(TabAll,L"All");button(TabApps,L"Apps");button(TabBackground,L"Background");button(TabServices,L"Windows and services");button(AttentionCard,L"Need attention");
  chooseTab();
  FixmereLatency_=environment_.preview?std::wstring{}:home::availableConnectedTool(home::FixmereMonitorTool,home::FixmereLatencyTool);
  auto list=child(Entries,WC_LISTVIEWW,L"Processes",WS_TABSTOP|LVS_REPORT|LVS_OWNERDATA|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_SHAREIMAGELISTS);ListView_SetExtendedListViewStyle(list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
  const wchar_t* columns[ColumnCount]={L"Process",L"PID",L"CPU",L"Memory",L"Disk I/O",L"Publisher",L"Path",L"User"};for(int i=0;i<ColumnCount;++i){LVCOLUMNW c{};c.mask=LVCF_TEXT|LVCF_WIDTH|LVCF_FMT;c.fmt=i>=PidColumn&&i<=IoColumn?LVCFMT_RIGHT:LVCFMT_LEFT;c.pszText=const_cast<wchar_t*>(columns[i]);c.cx=100;ListView_InsertColumn(list,i,&c);}ui::modern(list);ui::polishList(list);
  cellTip_=CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,nullptr,WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,0,0,0,0,window_,nullptr,GetModuleHandleW(nullptr),nullptr);
  if(cellTip_){
   TOOLINFOW tip{};tip.cbSize=sizeof(tip);tip.hwnd=list;tip.uId=1;tip.uFlags=TTF_TRACK|TTF_ABSOLUTE;tip.lpszText=const_cast<wchar_t*>(L"");
   SendMessageW(cellTip_,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));SendMessageW(cellTip_,TTM_SETMAXTIPWIDTH,0,ui::d(480));
   SetWindowSubclass(list,cellHover,32,reinterpret_cast<DWORD_PTR>(this));
   SetWindowSubclass(ListView_GetHeader(list),cellHover,32,reinterpret_cast<DWORD_PTR>(this));
  }
  child(Selected,L"STATIC",L"Selected process",SS_OWNERDRAW);child(Chart,L"STATIC",L"History of the selected process",SS_OWNERDRAW);
  child(Findings,L"STATIC",L"What was found",SS_OWNERDRAW);
  auto panes=child(PaneCombo,WC_COMBOBOXW,L"Detail view",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);for(unsigned i=0;i<8;++i)SendMessageW(panes,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(paneName(static_cast<Pane>(i))));SendMessageW(panes,CB_SETCURSEL,0,0);ui::dropdown(panes);
  keep(Reveal,ui::glyphButton(window_,L"Reveal",Base+Reveal,0xE890,ui::accent,true));
  keep(Copy,ui::glyphButton(window_,L"Copy details",Base+Copy,0xE8C8,ui::accent,true));
  if(cellTip_)for(const auto c:{Reveal,Copy,Options}){
   TOOLINFOW tip{};tip.cbSize=sizeof(tip);tip.hwnd=window_;
   tip.uId=reinterpret_cast<UINT_PTR>(controls_[c]);tip.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
   tip.lpszText=const_cast<wchar_t*>(c==Options?L"Options":c==Reveal?L"Reveal or hide sensitive values":L"Copy details");
   SendMessageW(cellTip_,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tip));
  }
  auto details=child(Details,L"EDIT",L"Select a process to see its details.",WS_TABSTOP|ES_READONLY|ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL);SendMessageW(details,WM_SETFONT,reinterpret_cast<WPARAM>(ui::captionFont),FALSE);UINT stop=64;SendMessageW(details,EM_SETTABSTOPS,1,reinterpret_cast<LPARAM>(&stop));ui::modern(details);ui::autoScroll(details);
  button(OpenFolder,L"Open folder");button(ShowDetails,L"Details");button(End,L"End process…");button(EndTree,L"End tree…");keep(Status,ui::text(window_,L"",Base+Status,ui::captionFont,SS_CENTERIMAGE|SS_ENDELLIPSIS));ui::secondary(controls_[Status]);button(Cancel,L"Cancel");
 }
 void copySelection(){if(!clipboard_)return;DWORD first=0,last=0;SendMessageW(controls_[Details],EM_GETSEL,reinterpret_cast<WPARAM>(&first),reinterpret_cast<LPARAM>(&last));const auto value=text(controls_[Details]);const auto a=std::min<std::size_t>(first,value.size()),b=std::min<std::size_t>(last,value.size());if(b>a)clipboard_(value.substr(a,b-a));}
 static LRESULT CALLBACK editGuard(HWND w,UINT message,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR data){auto self=reinterpret_cast<Window*>(data);try{if(message==WM_COPY){self->copySelection();return 0;}if(message==WM_CUT||message==WM_PASTE||message==WM_CLEAR||message==WM_CONTEXTMENU)return 0;if(message==WM_KEYDOWN&&(GetKeyState(VK_CONTROL)&0x8000)&&(a=='C'||a==VK_INSERT)){self->copySelection();return 0;}if(message==WM_CHAR&&(a==3||a==22||a==24))return 0;if(message==WM_NCDESTROY)RemoveWindowSubclass(w,editGuard,id);}catch(...){return 0;}return DefSubclassProc(w,message,a,b);}
 static void words(HDC dc,const std::wstring& value,RECT r,HFONT font,COLORREF colour,UINT align,bool ellipsize=true){auto old=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,colour);DrawTextW(dc,value.c_str(),-1,&r,align|DT_SINGLELINE|((ellipsize&&!(align&DT_PATH_ELLIPSIS))?static_cast<UINT>(DT_END_ELLIPSIS):0u)|DT_NOPREFIX);SelectObject(dc,old);}
 static COLORREF slate(){return ui::tokenColor(RGB(96,114,132),COLOR_WINDOWTEXT);}
 // One colour for each resource, in its card, its bars and its graphs; amber and red stay for warnings.
 struct Tint {COLORREF ink,fill;};
 static Tint resource(int view){
  static constexpr Tint tints[]={{RGB(31,111,191),RGB(227,239,251)},{RGB(122,91,196),RGB(236,231,250)},{RGB(21,135,127),RGB(220,243,240)},{RGB(168,111,0),RGB(253,240,213)},{RGB(194,87,31),RGB(253,234,221)}};
  const auto& t=tints[std::clamp(view,1,5)-1];return {ui::tokenColor(t.ink,COLOR_WINDOWTEXT),ui::tokenColor(t.fill,COLOR_BTNFACE)};
 }
 // The views: 0 all, 1-5 every process ranked by a resource, 6 need attention, 7-9 chosen sections.
 static constexpr int AttentionView=6;
 static int cardView(int c){switch(c){case TabCpu:return 1;case TabMemory:return 2;case TabDisk:return 3;case TabNetwork:return 4;case TabGpu:return 5;case AttentionCard:return AttentionView;case TabApps:return 7;case TabBackground:return 8;case TabServices:return 9;default:return 0;}}
 // Card: name in its colour, the reading, what it means, and the last minute as a graph that fills the bottom of the card.
 void resourceCard(HDC dc,RECT r,Control id,UINT state){
  const auto& system=controller_->system();const bool memoryKnown=Controller::known(system.physicalUsed)&&Controller::known(system.physicalTotal)&&*system.physicalTotal.value>0;
  const int view=cardView(id);const bool chosen=tab_==view;const auto tint=resource(view);
  const bool line=r.bottom-r.top<ui::d(46),tall=r.bottom-r.top>=ui::d(76);
  HBRUSH ground=CreateSolidBrush(ui::ground);FillRect(dc,&r,ground);DeleteObject(ground);
  ui::roundRect(dc,r,ui::d(8),chosen||GetPropW(controls_[id],L"FixmereHover")?ui::tintAccent():ui::white,chosen?tint.ink:ui::hairline(),chosen?float(ui::d(2)):1.f);
  std::wstring value=L"—",name,sub;double top=100.0;const std::deque<float>* q=nullptr;const auto* at=&pcAt_;
  const auto percentCard=[&](const wchar_t* title,const std::deque<float>& series){name=title;q=&series;if(const auto v=latest(series))value=percent(*v);top=(std::max)(10.0,peak(pcAt_,series,0.0)*1.25);};
  switch(id){
  case TabCpu:percentCard(L"CPU",pcCpu_);sub=std::to_wstring(cores_)+(cores_==1?L" logical processor":L" logical processors");break;
  case TabMemory:name=L"Memory";q=&pcMemory_;if(memoryKnown){value=size(static_cast<double>(*system.physicalUsed.value));sub=L"of "+size(static_cast<double>(*system.physicalTotal.value));}break;
  case TabDisk:name=L"Disk I/O";q=&pcIo_;if(const auto v=latest(pcIo_))value=rate(*v);sub=L"all programs together";top=peak(pcAt_,pcIo_,65536.0)*1.25;break;
  case TabGpu:percentCard(L"GPU",pcGpu_);sub=!gpuRead_?L"not readable here":adapters_.empty()?L"busiest engine":extras::gpuName(adapters_,busyGpu_);break;
  case TabNetwork:name=L"Network";q=&pcNet_;at=&pcNetAt_;if(const auto v=latest(pcNet_))value=rate(*v);sub=L"send and receive";top=peak(pcNetAt_,pcNet_,32768.0)*1.25;break;
  default:return;
  }
  const int inset=ui::d(line?8:12);const RECT head{r.left+inset,r.top+ui::d(line?0:8),r.right-inset,line?r.bottom:r.top+ui::d(28)};
  const int room=head.right-head.left-ui::textPx(controls_[id],ui::strong,value.c_str())-ui::d(6);
  if(room<ui::textPx(controls_[id],ui::strong,name.c_str()))name=id==TabMemory?L"RAM":id==TabDisk?L"Disk":id==TabNetwork?L"Net":name; /* a narrow card keeps a whole word */
  words(dc,name,RECT{head.left,head.top,head.left+std::max(0,room),head.bottom},ui::strong,tint.ink,DT_LEFT|DT_VCENTER);
  words(dc,value,head,ui::strong,ui::ink,DT_RIGHT|DT_VCENTER);
  if(tall)words(dc,sub,RECT{head.left,head.bottom,head.right,head.bottom+ui::d(16)},ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
  if(!line&&at->size()>=2){
   const int edge=ui::d(chosen?2:1),saved=SaveDC(dc);const RECT plot{r.left+edge,head.bottom+ui::d(tall?18:1),r.right-edge,r.bottom-edge};
   HRGN round=CreateRoundRectRgn(r.left+edge,r.top+edge,r.right-edge+1,r.bottom-edge+1,ui::d(15),ui::d(15));SelectClipRgn(dc,round);DeleteObject(round);
   spark(dc,plot,*at,*q,top,tint.ink,tint.fill);RestoreDC(dc,saved);
  }
  if(state&ODS_FOCUS){InflateRect(&r,-ui::d(4),-ui::d(4));DrawFocusRect(dc,&r);}
 }
 // Need attention stays red while something needs it; the other tabs are house tabs.
 void attentionTab(HDC dc,RECT r,UINT state){
  const bool chosen=tab_==AttentionView,any=attentionCount()>0,hot=GetPropW(controls_[AttentionCard],L"FixmereHover")!=nullptr;const int level=any?3:1;
  HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&r,back);DeleteObject(back);
  const auto ink=ui::tokenColor(any||chosen?strongTone(level):ui::ink,COLOR_WINDOWTEXT);
  ui::roundRect(dc,r,ui::d(6),any||chosen||hot?ui::tokenColor(tintTone(level),COLOR_WINDOW):ui::white,chosen||(any&&hot)||ui::highContrast?ink:any?CLR_NONE:ui::controlEdge(),chosen?float(ui::d(2)):1.f);
  words(dc,text(controls_[AttentionCard]),r,ui::body,ink,DT_CENTER|DT_VCENTER);
  if(state&ODS_FOCUS){InflateRect(&r,-ui::d(4),-ui::d(4));DrawFocusRect(dc,&r);}
 }
 // The answer line: what slows this PC down, or that nothing does. The whole strip is one button.
 void notice(HDC dc,RECT area,UINT state){
  HBRUSH back=CreateSolidBrush(ui::ground);FillRect(dc,&area,back);DeleteObject(back);
  const int level=answer_.level;const auto strong=level?strongTone(level):ui::accent;const bool tall=area.bottom-area.top>=ui::d(50);
  ui::roundRect(dc,area,ui::d(10),level?tintTone(level):ui::tintAccent(),ui::highContrast?ui::ink:level?CLR_NONE:RGB(198,219,238));
  const int side=ui::d(tall?36:24),mid=(area.top+area.bottom)/2;const RECT tile{area.left+ui::d(10),mid-side/2,area.left+ui::d(10)+side,mid-side/2+side};
  ui::roundRect(dc,tile,ui::d(tall?8:6),strong,CLR_NONE);ui::glyph(dc,tile,level?0xE7BA:0xE9D9,ui::white,tall?18:13);
  int right=area.right-ui::d(14);
  if(answer_.show!=verdicts::Show::Nothing){
   const int w=ui::textPx(controls_[Notice],ui::strong,L"Show it")+ui::d(24),h=ui::d(tall?32:26);const RECT pill{area.right-ui::d(10)-w,mid-h/2,area.right-ui::d(10),mid-h/2+h};
   const bool down=(state&ODS_SELECTED)!=0,hot=GetPropW(controls_[Notice],L"FixmereHover")!=nullptr;
   ui::roundRect(dc,pill,ui::d(6),ui::highContrast||level?strong:down?RGB(12,54,92):hot?RGB(19,69,116):ui::accent,CLR_NONE);
   words(dc,L"Show it",pill,ui::strong,ui::white,DT_CENTER|DT_VCENTER);right=pill.left-ui::d(12);}
  RECT title{tile.right+ui::d(12),area.top,right,area.bottom},detail=title;
  if(tall){title.top+=ui::d(8);title.bottom=mid+ui::d(1);detail.top=mid+ui::d(1);detail.bottom-=ui::d(8);}
  else detail.left=std::min<LONG>(right,title.left+ui::textPx(controls_[Notice],ui::strong,answer_.title.c_str())+ui::d(12));
  words(dc,answer_.title,title,ui::strong,ui::ink,DT_LEFT|DT_VCENTER);
  if(detail.right-detail.left>ui::d(60))words(dc,answer_.detail,detail,ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
  if(state&ODS_FOCUS){InflateRect(&area,-ui::d(4),-ui::d(4));DrawFocusRect(dc,&area);}
 }
 // Why the chosen process (or this PC) needs a look, in full words; Details lists the rest.
 void foundBox(HDC dc,RECT area){
  HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&area,back);DeleteObject(back);
  std::vector<verdicts::Finding> found;if(const auto* d=controller_->current()){if(const auto* t=trace(*d))found=t->findings;}else for(const auto& f:pcFindings_)found.push_back(f.finding);
  if(found.empty())return;const auto& f=found.front();ui::roundRect(dc,area,ui::d(8),ui::tokenColor(tintTone(f.level),COLOR_WINDOW),ui::highContrast?ui::ink:CLR_NONE);
  RECT t{area.left+ui::d(10),area.top+ui::d(5),area.right-ui::d(10),area.top+ui::d(23)};
  words(dc,f.tag+(found.size()>1?L"  +"+std::to_wstring(found.size()-1)+L" more in Details":L""),t,ui::strong,ui::tokenColor(strongTone(f.level),COLOR_WINDOWTEXT),DT_LEFT|DT_VCENTER);
  t.top=t.bottom;t.bottom=area.bottom-ui::d(4);const auto old=SelectObject(dc,ui::captionFont);SetTextColor(dc,ui::ink);DrawTextW(dc,f.reason.c_str(),-1,&t,DT_LEFT|DT_WORDBREAK|DT_EDITCONTROL|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);
 }
 static std::wstring signer(const Trace* t){if(!t||t->path.empty())return L"";if(!t->trusted)return L"Checking signature";switch(t->trust.state){case verdicts::Signed::Fixmere:return L"Verified Fixmere runtime";case verdicts::Signed::Signed:return t->trust.publisher.empty()?L"Signed":L"Signed by "+t->trust.publisher;case verdicts::Signed::Unsigned:return L"Unsigned";case verdicts::Signed::Invalid:return L"Signature does not verify";default:return L"Signature not readable";}}
 // The top of the rail: the selected process (icon, name, publisher, PID and path), or This PC.
 void identity(HDC dc,RECT area){
  HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&area,back);DeleteObject(back);const auto* d=controller_->current();
  RECT box{area.left,area.top+ui::d(5),area.left+ui::d(36),area.top+ui::d(41)};
  RECT name{box.right+ui::d(10),area.top+ui::d(2),area.right,area.top+ui::d(24)},sub{name.left,name.bottom,area.right,area.bottom};
  if(!d){ui::roundRect(dc,box,ui::d(8),ui::tintFill(),CLR_NONE);ui::glyph(dc,box,0xE7F4,slate(),18);words(dc,L"This PC",name,ui::strong,ui::ink,DT_LEFT|DT_VCENTER);
   words(dc,L"Select a process for history",sub,ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);return;}
  drawIcon(dc,box,d,18);words(dc,title(*d),name,ui::strong,ui::ink,DT_LEFT|DT_VCENTER);
  const auto path=d->entry.image.state==Knowledge::Known&&d->entry.image.value?*d->entry.image.value:std::wstring(L"Path cannot be read");const auto who=signer(trace(*d));
  auto old=SelectObject(dc,ui::captionFont);SetTextColor(dc,ui::muted);const auto line=L"PID "+std::to_wstring(d->entry.pid)+L"  ·  "+(title(*d)!=d->entry.snapshotName?d->entry.snapshotName+L"  ·  ":L"")+(who.empty()?path:who); /* the PID first: a long publisher is cut at its end */DrawTextW(dc,line.c_str(),-1,&sub,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);
 }
 // The last minute as graphs: CPU, memory and, in the disk, network or GPU view, that resource too; for the chosen process or for
 // the whole PC. Each graph wears its resource's colour and states its scale.
 void history(HDC dc,RECT area){
  HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&area,back);DeleteObject(back);const auto* d=controller_->current();const Trace* t=d?trace(*d):nullptr;
  const int third=tab_>=3&&tab_<=5?tab_:d?0:3;const bool across=(area.right-area.left)>(area.bottom-area.top)*12/5;const int gap=ui::d(across?16:10);
  int cells=third==5&&!t&&pcGpus_.size()>1?static_cast<int>(std::min<std::size_t>(pcGpus_.size(),5))+1:third?3:2;if(!across)while(cells>1&&(area.bottom-area.top-(cells-1)*gap)/cells<ui::d(48))--cells; /* fewer graphs rather than flat ones */
  const int along=((across?area.right-area.left:area.bottom-area.top)-(cells-1)*gap)/cells;
  int index=0;
  const auto draw=[&](int view,const wchar_t* title,const std::deque<std::uint64_t>& at,const std::deque<float>* q,double top,const std::wstring& value,const std::wstring& scale,const wchar_t* empty=L"Not readable on this PC"){
   if(index>=cells)return;const auto tint=resource(view);const int from=index*(along+gap);++index;
   const RECT r=across?RECT{area.left+from,area.top,area.left+from+along,area.bottom}:RECT{area.left,area.top+from,area.right,area.top+from+along};
   const RECT head{r.left,r.top,r.right,r.top+ui::d(20)};words(dc,title,head,ui::strong,tint.ink,DT_LEFT|DT_VCENTER);words(dc,value,head,ui::strong,ui::ink,DT_RIGHT|DT_VCENTER);
   const int name=ui::textPx(controls_[Chart],ui::strong,title)+ui::d(8),taken=ui::textPx(controls_[Chart],ui::strong,value.c_str())+ui::d(8);
   if(r.right-taken-r.left-name>=ui::textPx(controls_[Chart],ui::captionFont,scale.c_str()))words(dc,scale,RECT{r.left+name,r.top,r.right-taken,head.bottom},ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
   const RECT plot{r.left,head.bottom+ui::d(3),r.right,r.bottom};if(plot.bottom-plot.top<ui::d(10))return;
   const RECT base{plot.left,plot.bottom-std::max(1,ui::d(1)),plot.right,plot.bottom};HBRUSH rule=CreateSolidBrush(ui::hairline());FillRect(dc,&base,rule);DeleteObject(rule);
   if(!q||peak(at,*q,-1.0)<0.0)words(dc,q?L"No recent readings":empty,plot,ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);else spark(dc,plot,at,*q,top,tint.ink,tint.fill);};
  std::wstring gpuTitle;if(t){const auto& s=t->series;const auto cpu=latest(s.cpu),mem=latest(s.memory),io=latest(s.io),gpu=latest(t->gpu);
   const double cpuTop=peak(s.at,s.cpu,5.0)*1.25,memTop=peak(s.at,s.memory,16.0)*1.5,ioTop=peak(s.at,s.io,65536.0)*1.25,gpuTop=peak(s.at,t->gpu,5.0)*1.25;
   draw(1,L"CPU",s.at,&s.cpu,cpuTop,cpu?percent(*cpu):L"—",L"0–"+percent(cpuTop));
   draw(2,L"Memory",s.at,&s.memory,memTop,mem?size(static_cast<double>(*mem)*1048576.0):L"—",L"0–"+size(memTop*1048576.0));
   if(third==5)draw(5,pcGpus_.size()>1&&t->gpuOn?(gpuTitle=L"GPU, "+extras::gpuShortName(adapters_,t->gpuOn)).c_str():L"GPU",s.at,gpuRead_?&t->gpu:nullptr,gpuTop,gpu?percent(*gpu):L"—",L"0–"+percent(gpuTop));
   else if(third==4)draw(4,L"Connections",s.at,nullptr,0.0,t->connections>=0?std::to_wstring(t->connections):L"—",L"",t->connections>=0?L"Established TCP connections observed":L"Connection count unavailable");
   else if(third)draw(3,L"Disk I/O",s.at,&s.io,ioTop,io?rate(*io):L"—",L"0–"+rate(ioTop));
   return;
  }
  const auto cpu=latest(pcCpu_),mem=latest(pcMemory_),io=latest(pcIo_),gpu=latest(pcGpu_),net=latest(pcNet_);
  const double ioTop=peak(pcAt_,pcIo_,1048576.0)*1.25,netTop=peak(pcNetAt_,pcNet_,32768.0)*1.25;
  if(third==5&&pcGpus_.size()>1){ /* several GPUs: each has its own graph, and they take the place of the others */
   for(const auto& [id,q]:pcGpus_){const auto v=latest(q);draw(5,(gpuTitle=extras::gpuName(adapters_,id)).c_str(),pcAt_,gpuRead_?&q:nullptr,100.0,v?percent(*v):L"—",L"0–100%");}
   draw(1,L"CPU",pcAt_,&pcCpu_,100.0,cpu?percent(*cpu):L"—",L"0–100%");return;}
  draw(1,L"CPU",pcAt_,&pcCpu_,100.0,cpu?percent(*cpu):L"—",L"0–100%");
  draw(2,L"Memory",pcAt_,&pcMemory_,100.0,mem?percent(*mem):L"—",L"0–100%");
  if(third==5)draw(5,L"GPU",pcAt_,gpuRead_?&pcGpu_:nullptr,100.0,gpu?percent(*gpu):L"—",L"0–100%");
  else if(third==4)draw(4,L"Network",pcNetAt_,&pcNet_,netTop,net?rate(*net):L"—",L"0–"+rate(netTop));
  else draw(3,L"Disk I/O",pcAt_,&pcIo_,ioTop,io?rate(*io):L"—",L"0–"+rate(ioTop));
 }
 // CPU, I/O and GPU retain spikes by their timestamp. Memory and connections use their latest reading.
 double rankOf(const Display& d,int view)const{
  const Trace* t=trace(d);if(!t||d.exited||d.stale)return -2.0;
  switch(view){
  case 1:return peak(t->series.at,t->series.cpu,-1.0);
  case 2:{const auto m=memory(d);return m?static_cast<double>(*m):-1.0;}
  case 3:return peak(t->series.at,t->series.io,-1.0);
  case 4:return t->connections;
  case 5:return peak(t->series.at,t->gpu,-1.0);
  default:return 0.0;
  }
 }
 // All, Apps, Background and Windows are house tabs whose highlight glides; a ranked view shows every process, so All stays chosen.
 void chooseTab(){HWND row[]={controls_[TabAll],controls_[TabApps],controls_[TabBackground],controls_[TabServices]};ui::choose(row,4,tab_==AttentionView?-1:tab_<AttentionView?0:tab_-AttentionView);}
 void setTab(int view){
  using sections::Group;const auto bit=[](Group g){return 1u<<static_cast<unsigned>(g);};
  tab_=std::clamp(view,0,9);if(detailsInList()){controller_->clearSearch();details_=false;}
  if(tab_==AttentionView)controller_->view(nullptr,[this](const Display& d){return needsAttention(d);});
  else if(tab_>AttentionView)controller_->view(nullptr,{},tab_==7?bit(Group::Apps):tab_==8?bit(Group::Background):bit(Group::Windows)|bit(Group::Services)|bit(Group::System));
  else if(tab_==0)controller_->view(nullptr);
  else controller_->view([this](const Display& d){return rankOf(d,tab_);});
  const wchar_t* header=tab_==4?L"Connections":tab_==5?L"GPU":L"Disk I/O";
  LVCOLUMNW c{};c.mask=LVCF_TEXT;c.pszText=const_cast<wchar_t*>(header);ListView_SetColumn(controls_[Entries],IoColumn,&c);chooseTab();render();
 }
 // The Options menu, and the short menu of a row (right click, or the menu key). Each choice is a command of this window.
 void menu(bool row,POINT at){
  const auto m=CreatePopupMenu(),pace=CreatePopupMenu();if(!m||!pace){if(m)DestroyMenu(m);if(pace)DestroyMenu(pace);return;}
  const auto add=[&](int command,const wchar_t* caption,bool enabled=true,bool checked=false){AppendMenuW(m,MF_STRING|(enabled?0u:MF_GRAYED)|(checked?MF_CHECKED:0u),static_cast<UINT_PTR>(Base+command),caption);};
  if(controller_->current()){
   add(ShowDetails,showingDetails()?L"Overview":L"Details");add(OpenFolder,L"Open folder",fileExists());add(Properties,L"Properties",fileExists());
   AppendMenuW(m,MF_SEPARATOR,0,nullptr);add(End,L"End process…",controller_->canEnd());add(EndTree,L"End tree…",controller_->canEndTree());
   if(!row)AppendMenuW(m,MF_SEPARATOR,0,nullptr);
  }
  if(!row){
   add(Refresh,L"Refresh now\tF5");
   const wchar_t* paces[]={L"Every 0.5 s",L"Every 1 s",L"Every 5 s",L"Paused"};const Rate rates[]={Rate::Fast,Rate::Normal,Rate::Slow,Rate::Paused};
   for(int i=0;i<4;++i)AppendMenuW(pace,MF_STRING|(controller_->rate()==rates[i]?MF_CHECKED:0u),static_cast<UINT_PTR>(Base+RateFast+i),paces[i]);
   AppendMenuW(m,MF_POPUP|MF_STRING,reinterpret_cast<UINT_PTR>(pace),L"Refresh rate");
   add(ShowExited,L"Show processes that ended",true,exited_);add(ShowPath,L"Show path",true,path_);AppendMenuW(m,MF_SEPARATOR,0,nullptr);
   add(CrashHistory,L"Crash history…");add(MeasureLatency,L"Measure latency",!FixmereLatency_.empty()||environment_.preview);AppendMenuW(m,MF_SEPARATOR,0,nullptr);
   add(Reset,L"Reset counters");add(ClearHistory,L"Clear history");
  }
  const auto pick=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON|(row?TPM_LEFTALIGN:TPM_RIGHTALIGN),at.x,at.y,0,window_,nullptr);
  DestroyMenu(m);if(row)DestroyMenu(pace);if(pick&&window_)SendMessageW(window_,WM_COMMAND,static_cast<WPARAM>(pick),0);
 }
 // Always answers: the programs that crashed or hung, or why there is nothing to show; Fixmere Logs opens from here.
 void showCrashHistory(){
  const auto days=std::to_wstring(verdicts::CrashDays);
  if(!extrasArrived_&&environment_.extras){ui::notify(window_,L"Fixmere Monitor",L"Crash history is still loading",L"Fixmere Monitor is reading the Windows Application log. Try again in a moment.",TD_INFORMATION_ICON);return;}
  if(!crashesRead_){ui::notify(window_,L"Fixmere Monitor",L"Crash history could not be read",L"Windows did not let Fixmere Monitor read the Application log.",TD_WARNING_ICON);return;}
  std::wstring program;
  if(const auto* d=controller_->current()){
   const auto* path=selectedPath();program=verdicts::lower(path?*path:d->entry.snapshotName);
   if(const auto slash=program.find_last_of(L"\\/");slash!=program.npos)program.erase(0,slash+1);
  }
  const bool selectedCrashed=crashes_.count(program)!=0;
  const auto instruction=crashes_.empty()?std::wstring(L"No program crashes recorded"):
   std::to_wstring(crashes_.size())+(crashes_.size()==1?L" program crashed or stopped responding":L" programs crashed or stopped responding");
  const auto content=(crashes_.empty()?std::wstring(L"The Windows Application log has no program crashes or hangs."):crashHistoryText(crashes_,program))+
   L"\nLast "+days+L" days, from the Windows Application log.";
  TASKDIALOG_BUTTON buttons[]={{100,selectedCrashed?L"Open in Fixmere Logs":L"Open Fixmere Logs"},{IDCANCEL,L"Close"}};
  TASKDIALOGCONFIG c{};c.cbSize=sizeof(c);c.hwndParent=window_;c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_SIZE_TO_CONTENT;
  c.pszWindowTitle=L"Fixmere Monitor";c.pszMainIcon=TD_INFORMATION_ICON;c.pszMainInstruction=instruction.c_str();c.pszContent=content.c_str();
  c.cButtons=2;c.pButtons=buttons;c.nDefaultButton=IDCANCEL;
  if(ui::askConfig(c)!=100||environment_.preview)return;
  tool_links::open(window_,tool_links::path(L"Workspace",L"FixmereJob.exe"),
                   selectedCrashed?tool_links::encode(tool_links::Kind::Program,tool_links::identity(program)):std::wstring(L"--page log"),L"Fixmere Logs");
 }
 const std::wstring* selectedPath()const{const auto* d=controller_->current();return d&&d->entry.image.state==Knowledge::Known&&d->entry.image.value&&!d->entry.image.value->empty()?&*d->entry.image.value:nullptr;}
 bool fileExists()const{const auto* p=selectedPath();if(!p)return false;const auto a=GetFileAttributesW(p->c_str());return a!=INVALID_FILE_ATTRIBUTES&&!(a&FILE_ATTRIBUTE_DIRECTORY);}
 void openFolder(){if(!fileExists())return;const auto argument=L"/select,\""+*selectedPath()+L"\"";ShellExecuteW(window_,nullptr,L"explorer.exe",argument.c_str(),nullptr,SW_SHOWNORMAL);}
 void properties(){if(!fileExists())return;SHELLEXECUTEINFOW e{sizeof(e)};e.fMask=SEE_MASK_INVOKEIDLIST;e.hwnd=window_;e.lpVerb=L"properties";e.lpFile=selectedPath()->c_str();e.nShow=SW_SHOW;ShellExecuteExW(&e);}
 // A plain-text report for the job: the PC, what needs attention and why, and what the technician did in Fixmere Monitor.
 std::wstring report()const{
  wchar_t computer[MAX_COMPUTERNAME_LENGTH+1]{};DWORD n=MAX_COMPUTERNAME_LENGTH+1;GetComputerNameW(computer,&n);
  const auto network=latest(pcNet_);const auto counted=controller_->system().network.source;
  std::wstring out=L"Fixmere Monitor report\r\n"+bench_log::now()+L" · "+computer+L"\r\n\r\nThis PC\r\n"+controller_->status()+
   L"\r\nNetwork send + receive"+(counted==extras::NetworkSource::PhysicalAdapters?std::wstring(L" on active physical adapters"):L"")+
   L": "+(network?rate(*network):L"Unavailable")+L"\r\n";
  if(!pressureRead_)out+=L"Memory and disk pressure: not readable on this PC\r\n";else if(pcFindings_.empty())out+=pc_.at.size()<2||pc_.at.back()-pc_.at.front()<2*verdicts::Minute?L"Memory and disk pressure: still collecting (Fixmere Monitor needs two minutes of readings)\r\n":L"Memory and disk pressure: none in the last two minutes\r\n";
  for(const auto& f:pcFindings_)out+=L"  - "+f.finding.tag+L": "+f.finding.reason+L"\r\n";
  // Crash history for every program in the log, running or not, most often first (at most 15).
  const auto days=std::to_wstring(verdicts::CrashDays);
  if(!crashesRead_)out+=L"Crashes in the last "+days+L" days: the Application log could not be read\r\n";
  else if(crashes_.empty())out+=L"Crashes in the last "+days+L" days: none recorded in the Application log\r\n";
  else{std::vector<std::pair<int,std::wstring>> order;for(const auto& [program,c]:crashes_)order.push_back({c.crashes+c.hangs,program});
   std::stable_sort(order.begin(),order.end(),[](const auto& a,const auto& b){return a.first>b.first;});
   out+=L"Crashes in the last "+days+L" days (Windows Application log)\r\n";std::size_t shown=0;
   for(const auto& [total,program]:order){if(shown++==15){out+=L"  - and "+std::to_wstring(order.size()-15)+L" more programs\r\n";break;}const auto& c=crashes_.at(program);
    out+=L"  - "+program+L": "+verdicts::crashSummary(c.crashes,c.module,c.hangs)+L"\r\n";}}
  out+=L"\r\nNeeds attention\r\n";bool any=false;
  controller_->eachRow([&](const Display& d){if(!needsAttention(d))return;const auto& t=*trace(d);any=true;out+=t.name+L" (PID "+std::to_wstring(d.entry.pid)+L")"+(t.path.empty()?L"":L" · "+t.path)+(t.trusted?L" · "+signer(&t):L"")+L"\r\n";for(const auto& f:t.findings)out+=L"  - "+f.reason+L"\r\n";});
  if(!any)out+=L"Nothing was flagged.\r\n";out+=L"\r\nWhat was done in Fixmere Monitor\r\n";if(actions_.empty())out+=L"Nothing was changed.\r\n";for(const auto& a:actions_)out+=a+L"\r\n";return out;}
 void saveReport(){
  const auto text=report();const auto folder=environment_.preview?std::wstring{}:bench_log::lastFolder();std::wstring outcome;
  if(!folder.empty()&&bench_log::plainFolder(folder)){std::wstring stamp=bench_log::now();for(auto& c:stamp)if(c==L':'||c==L' ')c=L'-';const auto path=folder+(folder.back()==L'\\'?L"":L"\\")+L"Fixmere Monitor-report-"+stamp+L".txt";
   const bool ok=atomic_text_save::save(path,L"\xFEFF"+report_privacy::forDestination(path,text),atomic_text_save::Mode::CreateOnly);
   if(ok){bench_log::append(folder,{bench_log::now(),L"Fixmere Monitor",L"Report",report_privacy::forDestination(path,path),L"",L"",L"saved"});outcome=L"Report saved to "+path;}else outcome=L"The report could not be saved in the report folder";}
  if(outcome.empty()||outcome.compare(0,6,L"Report")!=0){const bool copied=clipboard_&&(environment_.copyInstead?environment_.copyInstead(folder.empty()):ui::offerCopy(window_,L"Fixmere Monitor",folder.empty()))&&clipboard_(report_privacy::redact(text));outcome=(outcome.empty()?L"No report folder is set":outcome)+(copied?L"; the report was copied to the clipboard":L"");}
  message_=outcome;messageUntil_=GetTickCount64()+8000;render();}
 void act(const wchar_t* what){const auto* d=controller_->current();if(!d)return;const auto target=d->entry.snapshotName+L" (PID "+std::to_wstring(d->entry.pid)+L")";actions_.push_back(bench_log::now()+L" · "+what+L" requested: "+target);bench_log::appendToLast({bench_log::now(),L"Fixmere Monitor",what,target,L"",L"",L"requested"});}
 // Two lines for each process: icon, name and what it is; then PID, bars in the resource colours, and the status over the publisher.
 LRESULT listDraw(NMLVCUSTOMDRAW* c){
  if(c->nmcd.dwDrawStage==CDDS_PREPAINT)return CDRF_NOTIFYITEMDRAW|CDRF_NOTIFYPOSTPAINT;
  if(c->nmcd.dwDrawStage==CDDS_POSTPAINT){blank(c->nmcd.hdc);return CDRF_DODEFAULT;}
  if(c->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){if(!ui::highContrast)if(const auto* l=controller_->line(static_cast<std::size_t>(c->nmcd.dwItemSpec));l&&!l->d){section(c->nmcd.hdc,static_cast<int>(c->nmcd.dwItemSpec),*l);return CDRF_SKIPDEFAULT;}return CDRF_NOTIFYSUBITEMDRAW;}
  if(c->nmcd.dwDrawStage!=(CDDS_ITEMPREPAINT|CDDS_SUBITEM)||ui::highContrast)return CDRF_DODEFAULT;
  const int row=static_cast<int>(c->nmcd.dwItemSpec),col=c->iSubItem;const auto* d=controller_->row(static_cast<std::size_t>(row));HWND list=controls_[Entries];RECT r{};
  if(!d||col<0||col>=ColumnCount||!ListView_GetSubItemRect(list,row,col,LVIR_BOUNDS,&r))return CDRF_DODEFAULT;
  const int span=ListView_GetColumnWidth(list,col);if(span<=0)return CDRF_SKIPDEFAULT;if(col==NameColumn)r.right=r.left+span;
  HDC dc=c->nmcd.hdc;const bool selected=ListView_GetItemState(list,row,LVIS_SELECTED)!=0;HBRUSH back=CreateSolidBrush(selected?ui::tintAccent():ui::white);FillRect(dc,&r,back);DeleteObject(back);
  const RECT divider{r.left,r.bottom-1,r.right,r.bottom};
  auto rule=CreateSolidBrush(ui::hairline());FillRect(dc,&divider,rule);DeleteObject(rule);
  RECT t=r;t.left+=ui::d(columnPadding);t.right-=ui::d(columnPadding);const Trace* past=trace(*d);
  const COLORREF ink=d->exited?ui::muted:ui::ink;
  const Line* l=controller_->line(static_cast<std::size_t>(row));const bool fold=folded(l);
  const int middle=(t.top+t.bottom)/2;
  /* a reading: its bar when the column has room for one, and the value on the right */
  const auto show=[&](const std::wstring& value,std::optional<double> share,int view,int level=0){
   const RECT track{t.left,middle-ui::d(2),t.left+ui::d(barWidth),middle+ui::d(2)};
   if(share&&t.right-track.right>=ui::textPx(list,ui::body,value.c_str())+ui::d(4))meter(dc,track,*share,resource(view).ink);
   words(dc,value,t,ui::body,level>=2?strongTone(level):ink,DT_RIGHT|DT_VCENTER);};
  switch(col){
   case NameColumn:{if(l){t.left+=ui::d(18)*l->depth;if(fold)ui::glyph(dc,RECT{t.left-ui::d(6),t.top,t.left+ui::d(12),t.bottom},l->open?0xE70D:0xE76C,ui::muted,9);t.left+=ui::d(14);}
    const RECT box{t.left,middle-ui::d(12),t.left+ui::d(24),middle+ui::d(12)};drawIcon(dc,box,d,14);t.left=box.right+ui::d(10);
    words(dc,controller_->cell(static_cast<std::size_t>(row),0),RECT{t.left,middle-ui::d(18),t.right,middle+ui::d(1)},ui::strong,ink,DT_LEFT|DT_VCENTER);
    const auto look=rowLook(*d,l);const bool flagged=!look.pill.empty()&&!ListView_GetColumnWidth(list,path_?PathColumn:PublisherColumn); /* no publisher column: the status stands here */
    const auto file=title(*d)==d->entry.snapshotName?std::wstring():d->entry.snapshotName;
    const auto onGpu=tab_==5&&pcGpus_.size()>1&&past&&past->gpuOn?extras::gpuShortName(adapters_,past->gpuOn):std::wstring(); /* several GPUs: which one this program uses */
    words(dc,!onGpu.empty()&&!flagged?onGpu+(file.empty()?L"":L" · "+file):flagged?look.pill+(file.empty()?L"":L" · "+file):(file.empty()?kind(*d,l):!fold&&verdicts::oddPlace(facts(*d).path).empty()?file:file+L" · "+kind(*d,l)),RECT{t.left,middle+ui::d(1),t.right,middle+ui::d(17)},ui::captionFont,flagged&&look.level>=2?strongTone(look.level):ui::muted,DT_LEFT|DT_VCENTER);break;}
   case PidColumn:words(dc,std::to_wstring(d->entry.pid),t,ui::body,ui::muted,DT_RIGHT|DT_VCENTER);break;
   case CpuColumn:{const auto cpu=fold?l->cpu:d->cpu;show(cpu?percent(*cpu):L"—",cpu?std::optional<double>(*cpu/100.0):std::nullopt,1,cpu?cpuLevel(*cpu):0);break;}
   case MemoryColumn:{
    const auto used=fold?l->memory:memory(*d);const auto& total=controller_->system().physicalTotal;std::optional<double> share;
    if(used&&Controller::known(total)&&*total.value>0)share=static_cast<double>(*used)/static_cast<double>(*total.value);
    show(used?size(static_cast<double>(*used)):L"—",share,2,share?memoryBarTone(*share):0);break;}
   case IoColumn:{
    if(tab_==4){std::wstring connections=L"—";if(past&&past->connections>=0){connections=std::to_wstring(past->connections);if(past->listening)connections+=L" · "+std::to_wstring(past->listening)+L" listening";}show(connections,{},4);}
    else if(tab_==5){const auto g=past?latest(past->gpu):std::optional<float>{};show(g?percent(*g):L"—",g?std::optional<double>(*g/100.0):std::nullopt,5);}
    else{const auto io=fold?ioSum(*l):past&&past->rate>=0.f?std::optional<double>(past->rate):std::nullopt;show(io?rate(*io):L"—",io?std::optional<double>(*io/largestIo_):std::nullopt,3);}
    break;}
   case PublisherColumn:case PathColumn:{
    const auto look=rowLook(*d,l);const auto who=whose(static_cast<std::size_t>(row),col,*d);
    if(look.pill.empty()){words(dc,who,t,ui::body,ink,DT_LEFT|DT_VCENTER);break;}
    const bool alone=who.empty()||look.pill.rfind(who,0)==0; /* "Unsigned" is not said twice */const RECT pill=alone?t:RECT{t.left,r.top+ui::d(2),t.right,middle+ui::d(3)};
    const auto drawn=ui::chip(dc,pill,look.pill,look.level,true,true);
    if(IsRectEmpty(&drawn))words(dc,look.pill,pill,ui::captionFont,look.level>=2?strongTone(look.level):ui::ink,DT_LEFT|DT_VCENTER);
    if(!alone)words(dc,who,RECT{t.left+ui::d(2),middle+ui::d(3),t.right,r.bottom-ui::d(2)},ui::captionFont,ui::muted,DT_LEFT|DT_VCENTER);
    break;}
   default:words(dc,controller_->cell(static_cast<std::size_t>(row),static_cast<unsigned>(source[col])),t,ui::body,ui::muted,DT_LEFT|DT_VCENTER|DT_PATH_ELLIPSIS);break;
  }
  return CDRF_SKIPDEFAULT;
 }
 std::wstring whose(std::size_t row,int column,const Display& d)const{
  if(column==PathColumn)return verdicts::pathLabel(controller_->cell(row,4));
  const auto* t=trace(d);return t&&t->trusted?verdicts::publisherLabel(t->trust):L"—";
 }
 // The quiet line under a name: how many processes it folds, where it runs from when that is unusual, or what kind it is.
 std::wstring kind(const Display& d,const Line* l)const{
  if(folded(l))return std::to_wstring(l->members.size())+L" processes";
  const auto f=facts(d);if(const auto place=verdicts::oddPlace(f.path);!place.empty())return L"runs from "+place;
  static const wchar_t* kinds[]={L"app",L"background",L"part of Windows",L"service",L"Windows kernel"};return kinds[static_cast<std::size_t>(sections::classify(f))];
 }
 // Section totals share one line across the list.
 void section(HDC dc,int row,const Line& l){
  HWND list=controls_[Entries];RECT r{},client{};if(!ListView_GetItemRect(list,row,&r,LVIR_BOUNDS))return;GetClientRect(list,&client);r.right=std::max(r.right,client.right);
  const bool selected=ListView_GetItemState(list,row,LVIS_SELECTED)!=0;HBRUSH back=CreateSolidBrush(selected?ui::tintAccent():ui::tintSoft());FillRect(dc,&r,back);DeleteObject(back);
  if(row>0){HBRUSH line=CreateSolidBrush(ui::hairline());RECT top{r.left,r.top,r.right,r.top+std::max<LONG>(1,ui::d(1))};FillRect(dc,&top,line);DeleteObject(line);}
  RECT t=r;t.left+=ui::d(8);ui::glyph(dc,RECT{t.left,t.top,t.left+ui::d(16),t.bottom},l.open?0xE70D:0xE76C,ui::muted,9);t.left+=ui::d(22);
  words(dc,groupSummary(l),t,ui::strong,ui::ink,DT_LEFT|DT_VCENTER);
 }
 // The theme draws column dividers below the last row; the empty part of the list stays plain white.
 void blank(HDC dc){HWND list=controls_[Entries];RECT client{};GetClientRect(list,&client);RECT header{};GetWindowRect(ListView_GetHeader(list),&header);int top=header.bottom-header.top;const int count=ListView_GetItemCount(list);if(!count)return; /* the list paints its own empty text */RECT last{};if(ListView_GetItemRect(list,count-1,&last,LVIR_BOUNDS))top=std::max(top,static_cast<int>(last.bottom));if(ui::highContrast)return;
  /* the place kept for the scroll bar belongs to the rows while no bar shows */
  int used=0;for(int i=0;i<ColumnCount;++i)used+=ListView_GetColumnWidth(list,i);
  if(used-1<client.right)for(int i=ListView_GetTopIndex(list);i<count;++i){RECT row{};if(!ListView_GetItemRect(list,i,&row,LVIR_BOUNDS)||row.top>=client.bottom)break;const auto* l=controller_->line(static_cast<std::size_t>(i));if(l&&!l->d)continue;
   HBRUSH fill=CreateSolidBrush(ListView_GetItemState(list,i,LVIS_SELECTED)?ui::tintAccent():ui::white),line=CreateSolidBrush(ui::hairline());const RECT edge{used-1,row.top,client.right,row.bottom},under{used-1,row.bottom-1,client.right,row.bottom};
   FillRect(dc,&edge,fill);FillRect(dc,&under,line);DeleteObject(fill);DeleteObject(line);}
  if(top>=client.bottom)return;RECT r{client.left,top,client.right,client.bottom};HBRUSH back=CreateSolidBrush(ui::white);FillRect(dc,&r,back);DeleteObject(back);}
 std::wstring cellText(std::size_t row,int column)const{const auto* d=controller_->row(row);const auto* l=controller_->line(row);
  if(!d)return l&&column==NameColumn?std::wstring(l->open?L"▾ ":L"▸ ")+groupSummary(*l):std::wstring();
  if(column<0||column>=ColumnCount)return {};
  const bool who=column==PublisherColumn||column==PathColumn;
  if(who||column==NameColumn){const auto look=rowLook(*d,l);const auto value=who?whose(row,column,*d):controller_->cell(row,0)+(title(*d)==d->entry.snapshotName?L"":L" · "+d->entry.snapshotName);
   if(look.pill.empty()||look.pill==value||(!who&&ListView_GetColumnWidth(controls_[Entries],path_?PathColumn:PublisherColumn)))return value;
   return who?look.pill+L" · "+value:value+L" · "+look.pill;}
  if(source[column]>=0)return controller_->cell(row,static_cast<unsigned>(source[column]));
  const Trace* t=trace(*d);if(tab_==4)return t&&t->connections>=0?std::to_wstring(t->connections)+L" connections"+(t->listening?L" · "+std::to_wstring(t->listening)+L" listening":L""):L"—";if(tab_==5){const auto g=t?latest(t->gpu):std::optional<float>{};return g?percent(*g):L"—";}return t&&t->rate>=0.f?rate(t->rate):L"—";}
 LRESULT message(UINT m,WPARAM a,LPARAM b){if(LRESULT painted=0;ui::paintSurface(window_,m,painted))return painted;switch(m){
  case WM_CREATE:SetPropW(window_,L"FixmereCanvas",(HANDLE)1);ui::init(window_);ui::surface(window_);controls();if(!SetWindowSubclass(controls_[Details],editGuard,31,reinterpret_cast<DWORD_PTR>(this)))throw std::bad_alloc{};contrast();layout();lastTick_=GetTickCount64();if(!(environment_.armTimer?environment_.armTimer(window_):SetTimer(window_,Timer,50,nullptr))){error_=ERROR_NOT_ENOUGH_MEMORY;return -1;}render();return 0;
  case WM_SIZE:layout();if(controller_)findButton();return 0;
  case WM_DPICHANGED:ui::changeDpi(window_,a,b);contrast();layout();return 0;
  case WM_SETTINGCHANGE:if(!ui::settingsChanged(a,b))return 0;[[fallthrough]];case WM_THEMECHANGED:case WM_SYSCOLORCHANGE:ui::changeDpi(window_,MAKELONG(ui::dpi,ui::dpi),0);contrast();layout();return 0;
  case WM_GETMINMAXINFO:{auto info=reinterpret_cast<MINMAXINFO*>(b);info->ptMinTrackSize={ui::d(640),ui::d(400)};RECT work{};if(ui::workArea(window_,work)){info->ptMinTrackSize.x=std::min(info->ptMinTrackSize.x,work.right-work.left);info->ptMinTrackSize.y=std::min(info->ptMinTrackSize.y,work.bottom-work.top);}return 0;}
  case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:return ui::color(reinterpret_cast<HDC>(a),reinterpret_cast<HWND>(b));
  case WM_DRAWITEM:{auto item=reinterpret_cast<DRAWITEMSTRUCT*>(b);const auto owner=static_cast<int>(item->CtlID)-Base;
   if(owner==Chart){ui::buffered(item,[this](DRAWITEMSTRUCT* q){history(q->hDC,q->rcItem);});return TRUE;}
   if(owner==Findings){ui::buffered(item,[this](DRAWITEMSTRUCT* q){foundBox(q->hDC,q->rcItem);});return TRUE;}
   if(owner==AttentionCard){ui::buffered(item,[this](DRAWITEMSTRUCT* q){attentionTab(q->hDC,q->rcItem,q->itemState);});return TRUE;}
   for(auto id:resourceCards)if(owner==id){ui::buffered(item,[this,id](DRAWITEMSTRUCT* q){resourceCard(q->hDC,q->rcItem,id,q->itemState);});return TRUE;}
   if(owner==Selected){ui::buffered(item,[this](DRAWITEMSTRUCT* q){identity(q->hDC,q->rcItem);});return TRUE;}
   if(owner==Notice){ui::buffered(item,[this](DRAWITEMSTRUCT* q){notice(q->hDC,q->rcItem,q->itemState);});return TRUE;}
   if(ui::drawButton(b))return TRUE;break;}
  case WM_NOTIFY:{if(LRESULT drawn=0;ui::customDraw(b,drawn))return drawn;auto header=reinterpret_cast<NMHDR*>(b);
   if(header->hwndFrom!=controls_[Entries])break;if(LRESULT shown=0;grouped::emptyText(b,shown,controls_[Entries],!text(controls_[Filter]).empty()||controller_->showingSearch()?L"No matching processes.":tab_==AttentionView?L"No process needs attention.":tab_>AttentionView?L"No process here.":L"Reading processes…"))return shown;if(header->code==NM_CUSTOMDRAW)return listDraw(reinterpret_cast<NMLVCUSTOMDRAW*>(b));if(header->code==LVN_GETDISPINFOW){auto info=reinterpret_cast<NMLVDISPINFOW*>(b);if(info->item.iItem>=0&&(info->item.mask&LVIF_TEXT)){const auto value=cellText(static_cast<std::size_t>(info->item.iItem),info->item.iSubItem);if(info->item.pszText&&info->item.cchTextMax>0)wcsncpy_s(info->item.pszText,static_cast<std::size_t>(info->item.cchTextMax),value.c_str(),_TRUNCATE);}return 0;}if(!updating_&&header->code==LVN_ITEMCHANGED){const int row=ListView_GetNextItem(controls_[Entries],-1,LVNI_SELECTED);if(row>=0){controller_->select(static_cast<std::size_t>(row));render();}return 0;}if(header->code==NM_CLICK||header->code==NM_DBLCLK){const auto item=reinterpret_cast<NMITEMACTIVATE*>(b);if(item->iItem>=0)if(const auto* l=controller_->line(static_cast<std::size_t>(item->iItem))){bool hit=!l->d||(folded(l)&&header->code==NM_DBLCLK);
   if(!hit&&folded(l)){RECT name{};ListView_GetSubItemRect(controls_[Entries],item->iItem,NameColumn,LVIR_BOUNDS,&name);hit=item->ptAction.x<name.left+ui::d(8+14);}
   if(hit&&controller_->toggle(static_cast<std::size_t>(item->iItem)))render();}return 0;}
  if(header->code==LVN_KEYDOWN){const auto key=reinterpret_cast<NMLVKEYDOWN*>(b)->wVKey;const int row=ListView_GetNextItem(controls_[Entries],-1,LVNI_FOCUSED);
   if(row>=0&&(key==VK_LEFT||key==VK_RIGHT||key==VK_SPACE))if(const auto* l=controller_->line(static_cast<std::size_t>(row));l&&(!l->d||folded(l))&&(key==VK_SPACE||(key==VK_RIGHT)!=l->open)&&controller_->toggle(static_cast<std::size_t>(row)))render();return 0;}
  if(header->code==LVN_COLUMNCLICK){const auto info=reinterpret_cast<NMLISTVIEW*>(b);if(info->iSubItem>=0&&info->iSubItem<ColumnCount&&source[info->iSubItem]>=0&&source[info->iSubItem]<4){if(tab_&&tab_<=AttentionView)setTab(0);controller_->sort(static_cast<Sort>(source[info->iSubItem]));render();}return 0;}break;}
  case WM_COMMAND:{if(updating_)return 0;const int id=LOWORD(a)-Base,event=HIWORD(a);if((id==Filter&&event==EN_CHANGE)||(id==FindScope&&event==CBN_SELCHANGE)){queryChanged();render();return 0;}if(id==PaneCombo&&event==CBN_SELCHANGE){const auto index=SendMessageW(controls_[PaneCombo],CB_GETCURSEL,0,0);if(index>=0&&index<8)controller_->requestPane(static_cast<Pane>(index));render();return 0;}if(event!=BN_CLICKED)return 0;switch(id){case CrashHistory:showCrashHistory();return 0;case MeasureLatency:if(!environment_.preview&&!home::openConnectedTool(window_,home::availableConnectedTool(home::FixmereMonitorTool,home::FixmereLatencyTool)))ui::notify(window_,L"Fixmere Monitor",L"Fixmere Latency could not open",L"Check that Fixmere Latency is available in this Fixmere installation.",TD_ERROR_ICON);return 0;case ShowPath:path_=!path_;layout();break;case Notice:showAnswer();return 0;
   case Options:{RECT r{};GetWindowRect(controls_[Options],&r);menu(false,{r.right,r.bottom+ui::d(4)});return 0;}
   case ShowDetails:details_=!showingDetails();controller_->clearSearch();break;
   case RateFast:controller_->rate(Rate::Fast);break;case RateNormal:controller_->rate(Rate::Normal);break;case RateSlow:controller_->rate(Rate::Slow);break;case RatePaused:controller_->rate(Rate::Paused);break;
   case Refresh:controller_->refresh();break;case FindRun:if(controller_->showingSearch()||detailsInList()){controller_->clearSearch();details_=false;}else controller_->find(findScope(),text(controls_[Filter]));break;case ShowExited:exited_=!exited_;controller_->showExited(exited_);break;case Reset:controller_->resetCounters();pcNetAt_.clear();pcNet_.clear();for(auto& pair:traces_)pair.second.ioAt=0;break;case ClearHistory:controller_->clearHistory();break;case Reveal:controller_->reveal(!controller_->revealed());break;case Copy:controller_->copy();break;case End:if(controller_->end())act(L"End process");break;case EndTree:if(controller_->endTree())act(L"End tree");break;case OpenFolder:openFolder();break;case Properties:properties();break;case SaveReport:saveReport();break;case AttentionCard:case TabAll:case TabApps:case TabBackground:case TabServices:case TabCpu:case TabMemory:case TabDisk:case TabNetwork:case TabGpu:{const int view=cardView(id);setTab(view==tab_?0:view);return 0;}case Cancel:controller_->cancel();break;default:return 0;}render();return 0;}
  case WM_CONTEXTMENU:if(reinterpret_cast<HWND>(a)==controls_[Entries]&&controller_->current()){POINT at{static_cast<short>(LOWORD(b)),static_cast<short>(HIWORD(b))};
   if(b==-1){const int row=ListView_GetNextItem(controls_[Entries],-1,LVNI_SELECTED);RECT r{};if(row<0||!ListView_GetItemRect(controls_[Entries],row,&r,LVIR_LABEL))return 0;at={r.left+ui::d(40),r.bottom};ClientToScreen(controls_[Entries],&at);}
   menu(true,at);return 0;}break;
  case WM_TIMER:if(a==Timer){const auto now=GetTickCount64();const auto elapsed=now-lastTick_;lastTick_=now;pulse();if(window_&&!controller_->closing())controller_->tick(elapsed);return 0;}break;
  case WM_CLOSE:pulse();if(window_){if(controller_->requestClose()){signalStop();DestroyWindow(window_);}else render();}return 0;
  case WM_NCDESTROY:{auto w=window_;KillTimer(w,Timer);ui::clearCards(w);window_=nullptr;return DefWindowProcW(w,m,a,b);}
 }return DefWindowProcW(window_,m,a,b);}
 void showCellTip(HWND target,POINT p,bool inside){
  const auto list=controls_[Entries];
  TOOLINFOW tip{};tip.cbSize=sizeof(tip);tip.hwnd=list;tip.uId=1;
  std::wstring value;
  if(inside&&target==ListView_GetHeader(list)){
   HDHITTESTINFO hit{};hit.pt=p;
   if(SendMessageW(target,HDM_HITTEST,0,reinterpret_cast<LPARAM>(&hit))==MemoryColumn)
    value=L"Working set as a share of this PC's total physical RAM. The number is amber from 10%, red from 25%.";
  }else if(inside){
   LVHITTESTINFO hit{};hit.pt=p;ListView_SubItemHitTest(list,&hit);
   if(hit.iItem>=0&&hit.iSubItem>=0&&hit.iSubItem<ColumnCount){
    const auto row=static_cast<std::size_t>(hit.iItem);const auto col=hit.iSubItem;
    const auto* line=controller_->line(row);
    auto label=cellText(row,col);
    if((col==NameColumn||col==PublisherColumn||col==PathColumn)&&line&&line->d){
     const auto& image=line->d->entry.image;
     if(image.state==Knowledge::Known&&image.value&&!image.value->empty()){
      value=col==PathColumn||label.empty()?*image.value:label+L"\r\n"+*image.value;
     }
    }
    if((col==PublisherColumn||col==PathColumn)&&line&&line->d)if(const auto look=rowLook(*line->d,line);!look.label.empty())value=L"Status: "+look.label+(value.empty()?L"":L"\r\n"+value);
    if(value.empty()&&!label.empty()){
     HDC dc=GetDC(list);SIZE measure{};
     auto old=SelectObject(dc,ui::body);
     GetTextExtentPoint32W(dc,label.c_str(),static_cast<int>(label.size()),&measure);
     SelectObject(dc,old);ReleaseDC(list,dc);
     const int padding=col==NameColumn?64+(line?18*line->depth:0):16;
     if((col==IoColumn&&tab_==4)||measure.cx+ui::d(padding)>ListView_GetColumnWidth(list,col))value=std::move(label);
    }
   }
  }
  if(value==tipText_)return;
  SendMessageW(cellTip_,TTM_TRACKACTIVATE,FALSE,reinterpret_cast<LPARAM>(&tip));
  tipText_=std::move(value);if(tipText_.empty())return;
  tip.lpszText=tipText_.data();
  SendMessageW(cellTip_,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tip));
  ClientToScreen(target,&p);SendMessageW(cellTip_,TTM_TRACKPOSITION,0,MAKELPARAM(p.x,p.y+ui::d(22)));
  SendMessageW(cellTip_,TTM_TRACKACTIVATE,TRUE,reinterpret_cast<LPARAM>(&tip));
 }
 static LRESULT CALLBACK cellHover(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR data){
  auto& self=*reinterpret_cast<Window*>(data);
  if(m==WM_MOUSEMOVE){
   TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,w,0};TrackMouseEvent(&track);
   self.showCellTip(w,{static_cast<short>(LOWORD(b)),static_cast<short>(HIWORD(b))},true);
  }else if(m==WM_KILLFOCUS||m==WM_KEYDOWN||m==WM_MOUSELEAVE||m==WM_MOUSEWHEEL||m==WM_VSCROLL||m==WM_LBUTTONDOWN)self.showCellTip(w,{},false);
  return DefSubclassProc(w,m,a,b);
 }
 static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b){auto self=reinterpret_cast<Window*>(GetWindowLongPtrW(w,GWLP_USERDATA));if(m==WM_NCCREATE){self=reinterpret_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams);self->window_=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));}if(!self)return DefWindowProcW(w,m,a,b);try{return self->message(m,a,b);}catch(...){if(self->controls_[Status])SetWindowTextW(self->controls_[Status],L"The view could not be updated. Readings so far are kept; choose Refresh or Close.");return m==WM_CREATE?-1:m==WM_NCCREATE?FALSE:0;}}
public:
 std::size_t attentionCount()const{std::size_t n=0;controller_->eachRow([&](const Display& d){if(needsAttention(d))++n;});return n;}
 const verdicts::Answer& answered()const{return answer_;}
 Window()=default;Window(const Window&)=delete;Window& operator=(const Window&)=delete;
 ~Window(){stopWorker();if(controller_&&controller_->busy())std::terminate();if(window_)DestroyWindow(window_);if(rows_)ImageList_Destroy(rows_);for(auto& pair:icons_)if(pair.second)DestroyIcon(pair.second);}
 bool create(const Hooks& hooks={},const Environment& environment={},HWND owner=nullptr)noexcept{try{if(window_)return true;controller_=std::make_unique<Controller>(hooks);controller_->group([this](const Display& d){return facts(d);});controller_->title([this](const Display& d){return title(d);});environment_=environment;clipboard_=hooks.clipboard;INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES|ICC_LINK_CLASS};InitCommonControlsEx(&common);WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=proc;cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);cls.hIcon=LoadIconW(cls.hInstance,MAKEINTRESOURCEW(1));cls.lpszClassName=L"Fixmere.Processes.Native";if(!RegisterClassW(&cls)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS){error_=GetLastError();return false;}if(!CreateWindowExW(WS_EX_CONTROLPARENT,cls.lpszClassName,L"Fixmere - Monitor",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1000,700,owner,nullptr,cls.hInstance,this)){if(!error_)error_=GetLastError();return false;}ui::initialSize(window_,1180,780);if(environment_.extras||environment_.trust)worker_=std::thread([this]{work();});return true;}catch(...){error_=ERROR_UNHANDLED_EXCEPTION;return false;}}
 HWND hwnd()const{return window_;}HWND control(Control id)const{return controls_[id];}Controller& controller(){return *controller_;}UINT dpi()const{return ui::dpi;}DWORD createError()const{return error_;}bool highContrast()const{return contrast_;}bool clipboardGuardInstalled()const{DWORD_PTR data=0;return controls_[Details]&&GetWindowSubclass(controls_[Details],editGuard,31,&data);}
 void inspectProcess(Identity identity){inspect_=identity;}
 void show(){if(window_)ShowWindow(window_,SW_SHOW);}void refresh(){controller_->refresh();render();}
 void pulse(){if(!window_)return;const bool changed=controller_->poll();if(controller_->closing()&&controller_->readyToDestroy()){DestroyWindow(window_);return;}if(changed)render();}
 bool translate(MSG* msg){if(!window_)return false;if(msg->message==WM_KEYDOWN&&(msg->hwnd==window_||IsChild(window_,msg->hwnd))){if(msg->wParam==VK_F5){SendMessageW(window_,WM_COMMAND,MAKEWPARAM(Base+Refresh,BN_CLICKED),0);return true;}if(msg->wParam==VK_ESCAPE){for(auto id:{FindScope,PaneCombo})if(SendMessageW(controls_[id],CB_GETDROPPEDSTATE,0,0))return false;if(!tipText_.empty()){showCellTip(controls_[Entries],{},false);return true;}if(controller_->busy()){controller_->cancel();render();}else SendMessageW(window_,WM_CLOSE,0,0);return true;}}return IsDialogMessageW(window_,msg)!=FALSE;}
};
}
