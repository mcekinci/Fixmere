#include "window.hpp"
#include "fixture_data.hpp"
#include <cassert>
#include <atomic>
#include <iostream>
#include <chrono>
#include <thread>
using namespace processes_ui;
static void drain(Window& w){const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(10);while(w.controller().busy()&&std::chrono::steady_clock::now()<end){w.pulse();std::this_thread::sleep_for(std::chrono::milliseconds(1));}assert(!w.controller().busy());}
int main(){ui::awareness();unsigned calls=0;std::atomic<unsigned> signatureReads{0};std::wstring copied;Hooks hooks;hooks.sample=[&](const auto&){return syntheticSample(++calls);};hooks.clipboard=[&](const std::wstring& text){copied=text;return true;};hooks.details=syntheticDetails;hooks.search=[](const auto& targets,bool limited,auto scope,const auto& query,const auto& op){
 return searchSnapshot(targets,limited,scope,query,op,[](auto id,auto selected,const auto& control){
  return syntheticDetails(id,searchPane(selected),control);
 });
 };hooks.confirmClose=[](const auto&){return true;};Environment env;env.extras=[](){return syntheticExtras(1);};env.trust=[&](const auto& path){++signatureReads;return syntheticTrust(path);};Window w;assert(w.create(hooks,env)&&w.clipboardGuardInstalled());w.refresh();drain(w);assert(w.controller().count()==8&&!w.controller().canEnd());/* All processes opens on its sections: line 0 is the Apps header (Fixmere.exe and the window that hangs), so the first process is line 1 */for(unsigned attempt=0;attempt<100&&!(w.controller().line(0)&&w.controller().line(0)->group==static_cast<int>(sections::Group::Apps));++attempt){w.refresh();drain(w);Sleep(5);}assert(w.controller().lines()>w.controller().count()&&!w.controller().row(0)&&w.controller().line(0)->group==static_cast<int>(sections::Group::Apps)&&w.controller().row(1));ListView_SetItemState(w.control(Entries),1,LVIS_SELECTED,LVIS_SELECTED);w.controller().select(1);w.pulse();assert(w.controller().selected());
 for(auto pane:{Pane::Threads,Pane::Modules,Pane::Services,Pane::Tcp,Pane::Handles}){SendMessageW(w.control(PaneCombo),CB_SETCURSEL,static_cast<WPARAM>(pane),0);SendMessageW(w.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(w.control(PaneCombo)),CBN_SELCHANGE),0);drain(w);assert(w.controller().pane()==pane&&w.controller().paneData().state==Knowledge::Known&&w.controller().paneData().rows.size()==1);assert(w.controller().details().find(w.controller().paneData().columns[0]+L": ")!=std::wstring::npos);if(pane==Pane::Services){SendMessageW(w.control(Details),EM_SETSEL,0,-1);SendMessageW(w.control(Details),WM_COPY,0,0);assert(!copied.empty()&&copied.find(L"--service")==std::wstring::npos);assert(w.controller().copy()&&copied.find(L"--service")!=std::wstring::npos);}}
 SendMessageW(w.control(FindScope),CB_SETCURSEL,static_cast<WPARAM>(SearchScope::Modules),0);
 SendMessageW(w.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(w.control(FindScope)),CBN_SELCHANGE),0);
 SetWindowTextW(w.control(Filter),L"example.dll");
 assert(w.controller().count()==8&&IsWindowEnabled(w.control(FindRun)));
 SendMessageW(w.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(w.control(FindRun)),BN_CLICKED),0);
 drain(w);
 assert(w.controller().showingSearch()&&w.controller().details().find(L"7 matches")!=std::wstring::npos);
 {// 640 x 400 has no room for the details: search results take the list's place until Back, and messages keep a line
  const auto on=[&](Control id){return (GetWindowLongW(w.control(id),GWL_STYLE)&WS_VISIBLE)!=0;};
  SetWindowPos(w.hwnd(),nullptr,0,0,ui::d(640),ui::d(400),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
  assert(on(Details)&&on(Reveal)&&on(Copy)&&!on(Entries)&&on(Status));
  wchar_t caption[32]{};GetWindowTextW(w.control(FindRun),caption,32);assert(!wcscmp(caption,L"Back")); // follows the size at once, also while paused
  RECT box{};GetClientRect(w.control(Details),&box);assert(box.bottom>=ui::d(68));
  SendMessageW(w.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(w.control(FindRun)),BN_CLICKED),0);
  assert(!w.controller().showingSearch()&&on(Entries)&&!on(Details)&&on(FindRun)&&IsWindowEnabled(w.control(FindRun)));
  SendMessageW(w.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(w.control(FindRun)),BN_CLICKED),0);drain(w);
  assert(w.controller().showingSearch()&&on(Details)&&!on(Entries)); // the same words can be searched again
 }
 SetWindowTextW(w.control(Filter),L"");
 assert(!w.controller().showingSearch()&&(GetWindowLongW(w.control(Entries),GWL_STYLE)&WS_VISIBLE));
 {// the sorted column carries the arrow; ranked views carry none
  const auto header=ListView_GetHeader(w.control(Entries));
  const auto arrow=[&](int column){HDITEMW item{};item.mask=HDI_FORMAT;Header_GetItem(header,column,&item);return item.fmt&(HDF_SORTUP|HDF_SORTDOWN);};
  const auto press=[&](int column){NMLISTVIEW n{};n.hdr.hwndFrom=w.control(Entries);n.hdr.idFrom=UINT_PTR(GetDlgCtrlID(w.control(Entries)));n.hdr.code=LVN_COLUMNCLICK;n.iSubItem=column;SendMessageW(w.hwnd(),WM_NOTIFY,n.hdr.idFrom,reinterpret_cast<LPARAM>(&n));};
  assert(arrow(NameColumn)==HDF_SORTUP&&!arrow(PidColumn));
  press(PidColumn);assert(arrow(PidColumn)==HDF_SORTUP&&!arrow(NameColumn));press(PidColumn);assert(arrow(PidColumn)==HDF_SORTDOWN);
  SendMessageW(w.control(TabCpu),BM_CLICK,0,0);for(int c=0;c<ColumnCount;++c)assert(!arrow(c));
  SendMessageW(w.control(TabAll),BM_CLICK,0,0);press(NameColumn);assert(arrow(NameColumn)==HDF_SORTUP);
  // Sort by in the menu of the list does the same without a mouse, also from a ranked view.
  const auto order=[&](Sort by){SendMessageW(w.hwnd(),WM_COMMAND,WPARAM(200+SortFirst+static_cast<int>(by)),0);};
  SendMessageW(w.control(TabCpu),BM_CLICK,0,0);order(Sort::Pid);assert(arrow(PidColumn)==HDF_SORTUP&&!arrow(NameColumn));
  order(Sort::Memory);assert(arrow(MemoryColumn)==HDF_SORTUP);order(Sort::Memory);assert(arrow(MemoryColumn)==HDF_SORTDOWN);
  order(Sort::Name);assert(arrow(NameColumn)==HDF_SORTUP);
 }
 for(int width:{640,700,1180,1280}){
  SetWindowPos(w.hwnd(),nullptr,0,0,ui::d(width),ui::d(width==640?400:680),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
  const auto list=w.control(Entries);
  RECT viewport{};GetClientRect(list,&viewport);
  int used=0;for(int column=0;column<9;++column)used+=ListView_GetColumnWidth(list,column);
  assert(used<=viewport.right&&!(GetWindowLongW(list,GWL_STYLE)&WS_HSCROLL));
  assert(ListView_GetColumnWidth(list,IoColumn)>=ui::textPx(list,ui::body,ioWidthSample)+ui::d(16));
  assert(viewport.bottom>=ui::d(68));
  const auto on=[&](Control id){return (GetWindowLongW(w.control(id),GWL_STYLE)&WS_VISIBLE)!=0;};
  if(width==640){assert(!on(Chart)&&!on(End));continue;} /* 640 x 400: the list has the whole place; the row menu has the actions */
  assert(on(Chart)&&on(End)&&on(ShowDetails)&&!on(Details)&&!on(PaneCombo));
  SendMessageW(w.control(ShowDetails),BM_CLICK,0,0);wchar_t caption[32]{};GetWindowTextW(w.control(ShowDetails),caption,32);
  assert(!on(Chart)&&on(Details)&&on(PaneCombo)&&on(Reveal)&&on(Copy)&&!wcscmp(caption,L"Overview"));
  RECT pane{},reveal{},copy{},detail{};
  GetWindowRect(w.control(PaneCombo),&pane);GetWindowRect(w.control(Reveal),&reveal);
  GetWindowRect(w.control(Copy),&copy);GetWindowRect(w.control(Details),&detail);
  assert(pane.right<reveal.left&&reveal.right<copy.left&&copy.right<=detail.right+1);
  assert(reveal.right-reveal.left>=ui::d(34)-1&&copy.right-copy.left>=ui::d(34)-1);
  assert(GetPropW(w.control(Reveal),L"FixmereGlyphOnly")&&GetPropW(w.control(Copy),L"FixmereGlyphOnly"));
  SendMessageW(w.control(ShowDetails),BM_CLICK,0,0);assert(on(Chart)&&!on(Details));
 }
 const auto label=[](HWND h){wchar_t value[128]{};GetWindowTextW(h,value,128);return std::wstring(value);};
 const auto click=[&](Control id){SendMessageW(w.control(id),BM_CLICK,0,0);};
 const auto command=[&](Control id){SendMessageW(w.hwnd(),WM_COMMAND,MAKEWPARAM(200+id,0),0);}; /* what the Options menu sends */
 assert((GetWindowLongW(w.control(TabNetwork),GWL_STYLE)&WS_TABSTOP)!=0);
 assert(ListView_GetColumnWidth(w.control(Entries),PidColumn)>=ui::d(48));
 {std::map<std::wstring,extras::Crashes> c{{L"a.exe",{1,0,L""}},{L"b.exe",{4,0,L"x.dll"}},{L"c.exe",{0,2,L""}}};
  assert(crashHistoryText(c,L"")==L"b.exe: 4 crashes (most often in x.dll)\nc.exe: closed 2 times after it stopped responding\na.exe: 1 crash\n");
  assert(crashHistoryText(c,L"a.exe").rfind(L"a.exe: 1 crash\n",0)==0);
  for(int i=0;i<20;++i)c[L"p"+std::to_wstring(i)+L".exe"]={1,0,L""};
  assert(crashHistoryText(c,L"").find(L"And 8 more programs")!=std::wstring::npos);}
 assert(followSelection(true,5,50,2,10)&&!followSelection(true,5,50,20,10)&&!followSelection(true,5,-1,2,10));
 assert(memoryBarTone(0.099)==0&&memoryBarTone(0.10)==2&&memoryBarTone(0.249)==2&&memoryBarTone(0.25)==3);
 if(!ui::highContrast)for(auto id:{FindScope,PaneCombo}){
  COMBOBOXINFO info{};info.cbSize=sizeof(info);DWORD_PTR data=0;
  assert(GetComboBoxInfo(w.control(id),&info)&&GetWindowSubclass(info.hwndList,ui::comboListProc,11,&data));
 }
 wchar_t heading[64]{};LVCOLUMNW column{};column.mask=LVCF_TEXT;column.pszText=heading;column.cchTextMax=64;
 assert(ListView_GetColumn(w.control(Entries),PublisherColumn,&column)&&std::wstring(heading)==L"Publisher");
 assert(ListView_GetColumnWidth(w.control(Entries),PublisherColumn)>0&&ListView_GetColumnWidth(w.control(Entries),PathColumn)==0);
 command(ShowPath);assert(ListView_GetColumnWidth(w.control(Entries),PublisherColumn)==0&&ListView_GetColumnWidth(w.control(Entries),PathColumn)>0);
 assert(ListView_GetColumn(w.control(Entries),PathColumn,&column)&&std::wstring(heading)==L"Path");
 command(ShowPath);
 command(RateSlow);assert(w.controller().rate()==Rate::Slow);command(RateNormal);assert(w.controller().rate()==Rate::Normal);
 for(unsigned attempt=0;signatureReads<7&&attempt<100;++attempt){w.refresh();drain(w);Sleep(5);}
 assert(signatureReads==7);
 for(unsigned i=0;i<4;++i){w.refresh();drain(w);}
 assert(signatureReads==7); // normal refreshes reuse all seven readable paths.
 click(TabNetwork);w.pulse();
 const auto chosen=[&](Control id){return GetPropW(w.control(id),L"FixmereSelected")!=nullptr;};
 assert(label(w.control(TabAll))==L"All 8"&&chosen(TabAll)); /* a ranked view still shows every process */
 wchar_t header[64]{};LVCOLUMNW info{};info.mask=LVCF_TEXT;info.pszText=header;info.cchTextMax=64;
 assert(ListView_GetColumn(w.control(Entries),4,&info)&&std::wstring(header)==L"Connections");
 for(unsigned attempt=0;attempt<100&&w.controller().row(0)->entry.pid!=101;++attempt){w.refresh();drain(w);Sleep(5);}
 assert(w.controller().row(0)->entry.pid==101); // observed established connections lead the Network view
 click(TabAll);assert(ListView_GetColumn(w.control(Entries),4,&info)&&std::wstring(header)==L"Disk I/O");
 assert(w.controller().count()==8);
 /* The tabs: their counts add up, and each shows its own processes in one list without headers. */
 assert(label(w.control(TabApps))==L"Apps 2"&&label(w.control(TabBackground))==L"Background 5"&&label(w.control(TabServices))==L"Windows and services 1");
 click(TabApps);assert(chosen(TabApps)&&!chosen(TabAll)&&w.controller().count()==2&&w.controller().line(0)->d);
 click(TabServices);assert(w.controller().count()==1&&w.controller().row(0)->entry.pid==103);
 click(TabBackground);assert(w.controller().count()==5);
 click(AttentionCard);
 for(unsigned attempt=0;attempt<100&&w.controller().count()!=2;++attempt){w.refresh();drain(w);Sleep(5);}
 assert(w.controller().count()==2&&!chosen(TabAll)&&!chosen(TabBackground)&&w.attentionCount()==2&&label(w.control(AttentionCard))==L"Need attention 2");
 for(std::size_t i=0;i<2;++i){const auto pid=w.controller().row(i)->entry.pid;assert(pid==102||pid==105);}
 click(TabAll);assert(w.controller().count()==8&&chosen(TabAll));
 /* The answer line names the first process that needs a look, and Show it leads to it. */
 w.refresh();drain(w);assert(w.answered().show==verdicts::Show::Attention&&label(w.control(Notice)).find(L"2 processes need a look, first svch0st.exe")!=std::wstring::npos);
 click(Notice);assert(w.controller().count()==2&&w.controller().selected()&&w.controller().current()->entry.pid==102);
 click(TabAll);
 click(TabCpu);assert(w.controller().lines()==8&&!w.controller().line(0));click(TabCpu);assert(w.controller().count()==8&&w.controller().line(0));
 for(UINT dpi:{96u,120u,144u,192u})for(const auto size:std::array<std::pair<int,int>,3>{{{640,400},{800,560},{1100,800}}}){RECT bounds{0,0,MulDiv(size.first,dpi,96),MulDiv(size.second,dpi,96)};SendMessageW(w.hwnd(),WM_DPICHANGED,MAKEWPARAM(dpi,dpi),reinterpret_cast<LPARAM>(&bounds));assert(w.dpi()==dpi);RECT client{};GetClientRect(w.hwnd(),&client);for(auto id:{Entries,Notice,Options,SaveReport,TabNetwork,AttentionCard,Status,Filter}){RECT r{};GetWindowRect(w.control(id),&r);MapWindowPoints(nullptr,w.hwnd(),reinterpret_cast<POINT*>(&r),2);assert(r.left>=0&&r.top>=0&&r.right<=client.right&&r.bottom<=client.bottom&&r.right>r.left&&r.bottom>r.top);}}
 w.controller().rate(Rate::Paused);const auto before=calls;MSG f5{};f5.hwnd=w.control(Filter);f5.message=WM_KEYDOWN;f5.wParam=VK_F5;assert(w.translate(&f5));drain(w);assert(calls==before+1);SendMessageW(w.hwnd(),WM_CLOSE,0,0);assert(!w.hwnd());
 {Environment contrast;contrast.highContrast=[]{return true;};Window hc;assert(hc.create({},contrast)&&hc.highContrast());SendMessageW(hc.hwnd(),WM_CLOSE,0,0);}
 {Environment broken;broken.armTimer=[](HWND){return UINT_PTR(0);};Window failed;assert(!failed.create({},broken)&&!failed.hwnd()&&!failed.controller().busy());}
 {std::atomic<bool> entered{false},release{false};Hooks slow;slow.sample=[&](const auto&){entered=true;while(!release)std::this_thread::yield();return syntheticSample(1);};slow.confirmClose=hooks.confirmClose;Window closing;assert(closing.create(slow));closing.refresh();while(!entered)std::this_thread::yield();SendMessageW(closing.hwnd(),WM_CLOSE,0,0);assert(closing.hwnd()&&closing.controller().closing());release=true;drain(closing);closing.pulse();assert(!closing.hwnd());}
 {/* friendly names: shown, sorted and found by, with the file name still searchable; an unsigned file does not get the name it claims */
  Environment named;named.preview=true;named.extras=env.extras;named.trust=env.trust;named.look=syntheticLook;Window v;assert(v.create(hooks,named));
  const auto names=[&]{std::map<DWORD,std::wstring> out;for(std::size_t i=0;i<v.controller().lines();++i)if(const auto* d=v.controller().row(i))out[d->entry.pid]=v.controller().cell(i,0);return out;};
  for(int attempt=0;attempt<200&&names()[106].rfind(L"Sample Browser",0)!=0;++attempt){v.refresh();drain(v);std::this_thread::sleep_for(std::chrono::milliseconds(20));}
  const auto shown=names();assert(shown.at(106).rfind(L"Sample Browser",0)==0&&shown.at(102).rfind(L"svch0st.exe",0)==0&&shown.at(104).rfind(L"Example app 4",0)==0);
  std::wstring last;for(std::size_t i=0;i<v.controller().lines();++i){const auto* d=v.controller().row(i);if(!d){last.clear();continue;}const auto name=v.controller().cell(i,0);assert(last.empty()||_wcsicmp(last.c_str(),name.c_str())<=0);last=name;}
  for(const wchar_t* query:{L"sample browser",L"Example app 6"}){v.controller().filter(query);assert(names().size()==1&&names().count(106));}
 }
 {Environment preview;preview.preview=true;preview.extras=env.extras;preview.trust=env.trust;
  auto profileHooks=hooks;
  unsigned profileSamples=0;
  profileHooks.sample=[&](const auto&){
   auto sample=syntheticSample(++profileSamples);
   sample.frame.rows[2].image.value=LR"(C:)" LR"(\Users\Fixture User\AppData\Roaming\svch0st.exe)";
   sample.frame.rows[5].image.value=LR"(C:)" LR"(\Users\Fixture User\AppData\Local\Temp\upd31\updater.exe)";
   return sample;
  };
  bool agree=false;unsigned asked=0;preview.copyInstead=[&](bool noFolder){assert(noFolder);++asked;return agree;};
  Window profile;assert(profile.create(profileHooks,preview));
  for(unsigned i=0;i<100&&profile.attentionCount()<2;++i){profile.refresh();drain(profile);Sleep(5);}
  copied.clear();
  SendMessageW(profile.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(profile.control(SaveReport)),BN_CLICKED),0);
  assert(asked==1&&copied.empty()); // a refused copy leaves the clipboard alone
  {static int events=0;const auto hook=SetWinEventHook(0x8019,0x8019,nullptr,[](HWINEVENTHOOK,DWORD,HWND,LONG,LONG,DWORD,DWORD){++events;},GetCurrentProcessId(),0,WINEVENT_OUTOFCONTEXT);assert(hook);
   SendMessageW(profile.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(profile.control(SaveReport)),BN_CLICKED),0);--asked;profile.refresh();drain(profile);
   MSG m;for(int i=0;i<100&&!events;++i){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE))DispatchMessageW(&m);Sleep(5);}UnhookWinEvent(hook);assert(events==1);} // the outcome is said once, not at every refresh
  agree=true;SendMessageW(profile.hwnd(),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(profile.control(SaveReport)),BN_CLICKED),0);
  assert(copied.find(L"Fixture User")==std::wstring::npos&&copied.find(L"%USERPROFILE%")!=std::wstring::npos);
  SendMessageW(profile.hwnd(),WM_CLOSE,0,0);
 }
 {// Crash history before the first extras reading says it is loading, never "could not be read"; then it lists programs.
  static std::atomic<bool> release{false};static std::wstring said;
  Environment slow;slow.preview=true;slow.extras=[]{while(!release)Sleep(5);return syntheticExtras(1);};
  Window crash;assert(crash.create(hooks,slow));
  const auto saved=ui::taskDialog;
  ui::taskDialog=[](const TASKDIALOGCONFIG* c,int* pressed,int*,BOOL*)->HRESULT{said=c->pszMainInstruction;if(pressed)*pressed=IDCANCEL;return S_OK;};
  SendMessageW(crash.hwnd(),WM_COMMAND,200+CrashHistory,0);
  assert(said==L"Crash history is still loading");
  release=true;
  for(int i=0;i<100&&said==L"Crash history is still loading";++i){Sleep(30);SendMessageW(crash.hwnd(),WM_TIMER,1,0);SendMessageW(crash.hwnd(),WM_COMMAND,200+CrashHistory,0);}
  assert(said.find(L"crashed or stopped responding")!=std::wstring::npos);
  ui::taskDialog=saved;SendMessageW(crash.hwnd(),WM_CLOSE,0,0);
 }
 {// Open folder starts Windows' own Explorer by its full path, not whatever "explorer.exe" is found first
  static std::wstring program,arguments;const auto shell=ui::shellRun;ui::shellRun=[](SHELLEXECUTEINFOW& e){program=e.lpFile?e.lpFile:L"";arguments=e.lpParameters?e.lpParameters:L"";return true;};
  wchar_t own[MAX_PATH]{};GetModuleFileNameW(nullptr,own,MAX_PATH);auto fileHooks=hooks;unsigned n=0;
  fileHooks.sample=[&](const auto&){auto s=syntheticSample(++n);for(auto& row:s.frame.rows)row.image.value=own;return s;};
  Environment preview;preview.preview=true;Window folder;assert(folder.create(fileHooks,preview));
  for(int i=0;i<100&&!folder.controller().row(1);++i){folder.refresh();drain(folder);}
  assert(folder.controller().selectIdentity({102,10002}));SendMessageW(folder.hwnd(),WM_COMMAND,200+OpenFolder,0);
  assert(program.size()>13&&program[1]==L':'&&!_wcsicmp(program.c_str()+program.size()-13,L"\\explorer.exe")&&arguments==L"/select,\""+std::wstring(own)+L"\"");
  ui::shellRun=shell;SendMessageW(folder.hwnd(),WM_CLOSE,0,0);
 }
 {Environment preview;preview.preview=true;Window route;assert(route.create(hooks,preview));
  SendMessageW(route.hwnd(),WM_COMMAND,200+MeasureLatency,0); /* the preview starts nothing */
  for(auto id:{Notice,Options,TabServices,AttentionCard,ShowDetails})assert(GetWindowLongW(route.control(id),GWL_STYLE)&WS_TABSTOP);
  route.inspectProcess({102,10002});route.refresh();drain(route);
  assert(route.controller().selected()&&route.controller().selected()->pid==102&&route.controller().selected()->creation==10002);
  route.refresh();drain(route);
  assert(route.controller().selectedRow()&&ListView_GetNextItem(route.control(Entries),-1,LVNI_SELECTED)==static_cast<int>(*route.controller().selectedRow()));
  assert(route.controller().selected()->pid==102&&route.controller().selected()->creation==10002);
  assert(!route.controller().selectIdentity({102,99999}));
  SendMessageW(route.hwnd(),WM_CLOSE,0,0);
 }
 std::cout<<"PASS Processes native window: inert rows, selection, Network ranking, attention filter, 400px/96-192DPI bounds, F5/paused, high contrast, timer failure and close drain\n";
}
