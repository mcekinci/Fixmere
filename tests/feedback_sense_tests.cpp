#define FIXMERE_SENSORS_PREVIEW
#define FIXMERE_FACE_ENGINE_TEST // its own PawnIO gate
#include "../src/fixmere_sensors.cpp"
#include <cassert>
#include <filesystem>
#include <fstream>
int announced=0;
void CALLBACK heard(HWINEVENTHOOK,DWORD,HWND w,LONG,LONG,DWORD,DWORD){if(w==app.status)++announced;}
std::wstring textOf(HWND w){wchar_t text[512]{};GetWindowTextW(w,text,512);return text;}
int main(){
 ui::awareness();INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};InitCommonControlsEx(&ic);
 app.preview=app.storagePreview=true;app.device=2;
 WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=windowProc;wc.lpszClassName=L"StorageFixture";assert(RegisterClassW(&wc));
 HWND w=CreateWindowW(wc.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,1100,800,nullptr,nullptr,wc.hInstance,nullptr);assert(w);
 const wchar_t* names[]={L"Temperature",L"Life used · lower is better",L"Spare blocks left · higher is better",L"Powered on",L"Read activity",L"Write activity"};
 const wchar_t* values[]={L"25 °C",L"1 %",L"100 %",L"176 h",L"0.0 MB/s",L"0.4 MB/s"};
 assert(app.preset==Preset::Storage&&app.picked.size()==3);
 const auto picked=app.picked;
 SendMessageW(w,WM_COMMAND,idReset,0);assert(app.paused&&app.picked==picked);
 SendMessageW(w,WM_COMMAND,idPause,0);assert(!app.paused&&app.picked==picked);
 SendMessageW(w,WM_COMMAND,idPause,0);SendMessageW(w,WM_COMMAND,idChip,0);
 assert(app.preset==Preset::Custom&&app.picked.size()==2);
 activateRow(1);assert(app.picked.size()==3&&app.preset==Preset::Custom);
 Board b;
 b.update({{L"CPU",L"Load (total)",Kind::Load,30},{L"Drive 0",L"Temperature",Kind::Temperature,25},
           {L"Drive 1",L"Temperature",Kind::Temperature,41},{L"Drive 1",L"Read activity",Kind::Throughput,2}});
 assert(savedPreset(L"")==Preset::Overview&&savedPreset(L"Storage")==Preset::Storage);
 assert(presetSeries(b,Preset::Overview).size()==1&&presetSeries(b,Preset::Battery).empty()&&presetSeries(b,Preset::Graphics).empty());
 assert(presetSeries(b,Preset::Storage,L"Drive 1").size()==2&&presetSeries(b,Preset::Temperatures)[0].first==L"Drive 1");
 b.update({{L"CPU",L"Package temperature",Kind::Temperature,51},{L"CPU",L"Load (total)",Kind::Load,10},
           {L"CPU",L"Package power",Kind::Power,12},{L"GPU",L"Load",Kind::Load,13},
           {L"GPU",L"Power (of its limit)",Kind::Percent,33},{L"GPU",L"Temperature",Kind::Temperature,49},
           {L"Battery",L"Charge",Kind::Percent,66},{L"Battery",L"Charge rate",Kind::Rate,-2}});
 assert(presetSeries(b,Preset::Cpu).size()==3&&presetSeries(b,Preset::Overview).back().first==L"GPU");
 assert(presetSeries(b,Preset::Graphics).size()==3&&presetSeries(b,Preset::Battery).size()==2);
 b.update({});assert(presetSeries(b,Preset::Storage,L"Drive 1").empty());
 int sampleIndex=8;
 for(UINT dpi:{96,120,144,168,192}){
  RECT spot{};GetWindowRect(w,&spot);SendMessageW(w,WM_DPICHANGED,MAKELONG(dpi,dpi),(LPARAM)&spot);
  for(int width:{1100,720}){
   SetWindowPos(w,nullptr,0,0,ui::d(width),ui::d(600),SWP_NOMOVE|SWP_NOZORDER);
   app.folded.insert(app.board.groups()[0]);rebuildView();assert(app.view.size()==1);
   app.folded.clear();storageSample(sampleIndex++);refresh();assert(app.view.size()==7);
   RECT viewport{},rowBounds{};
   GetClientRect(app.list,&viewport);
   assert(ListView_GetItemRect(app.list,0,&rowBounds,LVIR_BOUNDS));
   assert((viewport.bottom-rowBounds.top)%(rowBounds.bottom-rowBounds.top)==0);
   assert(!(GetWindowLongW(app.status,GWL_STYLE)&SS_CENTERIMAGE));
   if(width==720){wchar_t text[128]{};GetWindowTextW(app.chips[0],text,128);assert(std::wstring(text).find(L"D0 ")==0);}
   assert(cell(app.view[0],0).find(L"Temperature")!=std::wstring::npos);
   assert(ListView_GetColumnWidth(app.list,0)<=ui::d(254)&&ListView_GetColumnWidth(app.list,4)>0);
   for(int i=0;i<6;i++){
    ListView_EnsureVisible(app.list,i+1,FALSE);
    const auto& row=app.view[i+1];assert(cell(row,0)==names[i]);
    if(i==1||i==2)assert(ui::textPx(app.list,ui::captionFont,names[i])+ui::d(28)<=ListView_GetColumnWidth(app.list,0));
    const auto* series=primary(app.board,row);assert(series&&!series->recent.empty()&&series->recent.back()==series->last);
    RECT line{};ListView_GetItemRect(app.list,i+1,&line,LVIR_BOUNDS);
    for(int col=1;col<=5;col++){
     RECT part{};assert(ListView_GetSubItemRect(app.list,i+1,col,LVIR_BOUNDS,&part));
     assert(part.top==line.top&&part.bottom==line.bottom);
     if(col<5)assert(cell(row,col)==values[i]);
    }
   }
  }
 }

 // The number cards and the timeline for the keyboard and a screen reader.
 assert(textOf(app.summary).find(L"Hottest drive 25 °C")!=std::wstring::npos);
 assert(GetWindowLongPtrW(app.timeline,GWL_STYLE)&WS_TABSTOP);
 assert(SendMessageW(app.timeline,WM_GETDLGCODE,0,0)&DLGC_WANTARROWS);
 SetWindowPos(w,nullptr,-4000,0,ui::d(1100),ui::d(800),SWP_NOZORDER);ShowWindow(w,SW_SHOWNA);SetActiveWindow(w);SetFocus(app.timeline);
 assert(GetFocus()==app.timeline&&textOf(app.timeline)==L"Session timeline");
 SendMessageW(app.timeline,WM_KEYDOWN,VK_RIGHT,0);const int first=app.timelineX;assert(first>=0);
 assert(textOf(app.timeline).find(L"Temperature 25 °C")!=std::wstring::npos);
 SendMessageW(app.timeline,WM_KEYDOWN,VK_RIGHT,0);assert(app.timelineX>first);
 SendMessageW(app.timeline,WM_KEYDOWN,VK_LEFT,0);SendMessageW(app.timeline,WM_KEYDOWN,VK_LEFT,0);assert(app.timelineX==first);
 SetFocus(app.list);assert(app.timelineX==-1&&textOf(app.timeline)==L"Session timeline");
 // A failed install is said once.
 const HWINEVENTHOOK hook=SetWinEventHook(0x8019,0x8019,GetModuleHandleW(nullptr),heard,GetCurrentProcessId(),0,WINEVENT_INCONTEXT);assert(hook);
 app.installer=std::thread([]{});app.installWhy=L"stand-in";app.installOk=false;app.installDone=true;pawnDone();
 assert(announced==1&&textOf(app.status).find(L"could not be installed: stand-in")!=std::wstring::npos);UnhookWinEvent(hook);
 // An earlier Sensors that Windows ended left its marker: closing this one, which installed nothing, removes PawnIO.
 // A stand-in setup and registry: nothing on this PC is installed or removed.
 {
  const auto root=std::filesystem::temp_directory_path()/(L"Fixmere-sense-"+std::to_wstring(GetCurrentProcessId()));
  std::filesystem::create_directories(root/L"bin");SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str());
  app.pawnFolder=(root/L"bin").wstring()+L"\\";{std::ofstream setup(app.pawnFolder+L"PawnIO_setup.exe",std::ios::binary);setup<<"stand-in";}
  bool installed=true;std::vector<std::wstring> ran;
  pawnio::present=[&]{return installed;};pawnio::launch=[&](std::wstring c,DWORD){ran.push_back(c);installed=false;return DWORD(0);};
  pawnio::expected=pawnio::sha256(app.pawnFolder+L"PawnIO_setup.exe");
  const auto mark=pawnio::marker();assert(mark.rfind(root.wstring(),0)==0);
  std::filesystem::create_directories(std::filesystem::path(mark).parent_path());{std::ofstream file(mark);file<<"";}
  app.preview=false;DestroyWindow(w);
  assert(ran.size()==1&&ran[0].find(L"-uninstall")!=std::wstring::npos&&!std::filesystem::exists(mark));
  std::filesystem::remove_all(root);
 }
}
