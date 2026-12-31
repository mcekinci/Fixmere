// Capture the actual text rectangle used for the security product warning.
#define FIXMERE_CRASH_ANALYZER_PREVIEW
#define FIXMERE_CRASH_ANALYZER_FIXTURE
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <cwchar>
#include <filesystem>
static bool warningFits=false;
static int WINAPI checkDraw(HDC dc,LPCWSTR text,int length,LPRECT box,UINT flags){
 if(!(flags&DT_CALCRECT)&&text&&wcsstr(text,L"IT approval")){
  RECT needed=*box;
  DrawTextW(dc,text,length,&needed,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
  warningFits=needed.bottom<=box->bottom;
 }
 return DrawTextW(dc,text,length,box,flags);
}
#define DrawTextW checkDraw
#include "../src/fixmere_crash_analyzer.cpp"
#undef DrawTextW
int main(){
 ui::awareness();
 INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES|ICC_LINK_CLASS};
 InitCommonControlsEx(&common);
 app.preview=evidencePreview=true;
 WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=windowProc;
 cls.lpszClassName=L"FeedbackBsod";assert(RegisterClassW(&cls));
 HWND w=CreateWindowW(cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,ui::d(720),ui::d(620),nullptr,nullptr,cls.hInstance,nullptr);
 assert(w);
 ListView_SetItemState(app.crashes,1,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
 assert(selected()&&selected()->code==0x18B);
 app.scan->crashes[1].cause.driver=L"csagent.sys";
 assert(recommendation(*selected()).find(L"remove")==std::wstring::npos);
 for(int width:{720,1180}){
  SetWindowPos(w,nullptr,0,0,ui::d(width),ui::d(width==720?620:800),SWP_NOMOVE|SWP_NOZORDER);
  SendMessageW(w,WM_SIZE,0,0);status();
  assert(!(GetWindowLongW(app.status,GWL_STYLE)&SS_CENTERIMAGE));
  RECT r{};GetClientRect(app.detail,&r);
  HDC dc=GetDC(app.detail);warningFits=false;drawDetail(dc,r);ReleaseDC(app.detail,dc);
  assert(warningFits);
 }
  {// Keyboard and screen readers: the cards have a text, F5 reads again, the focus survives a read, the result is said once
  static int said=0;said=0;
  const auto label=[](HWND h){wchar_t t[512]{};GetWindowTextW(h,t,512);return std::wstring(t);};
  assert(label(app.summary).find(L"blue screen")!=std::wstring::npos&&label(app.summary).find(L" unexpected restarts")!=std::wstring::npos&&label(app.summary)[0]>=L'0'&&label(app.summary)[0]<=L'9');
  app.scan->windows=L"before";MSG key{};key.message=WM_KEYDOWN;key.wParam=VK_F5;
  EnableWindow(app.rescan,FALSE);assert(rescanKey(key)&&app.scan->windows==L"before");
  EnableWindow(app.rescan,TRUE);assert(rescanKey(key)&&app.scan->windows!=L"before");key.wParam=VK_F4;assert(!rescanKey(key));
  SetWindowPos(w,nullptr,-4000,0,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);ShowWindow(app.windowsBox,SW_SHOWNA);ShowWindow(w,SW_SHOWNA);SetActiveWindow(w);
  for(HWND from:{app.rescan,app.windowsBox}){
   SetFocus(from);assert(GetFocus()==from);app.busy=true;refresh();
   for(MSG m;PeekMessageW(&m,nullptr,ui::RefocusMessage,ui::RefocusMessage,PM_REMOVE);)DispatchMessageW(&m);
   assert(GetFocus()&&GetFocus()!=from&&IsWindowEnabled(GetFocus()));app.busy=false;refresh();
  }
  const auto hook=SetWinEventHook(0x8019,0x8019,GetModuleHandleW(nullptr),[](HWINEVENTHOOK,DWORD,HWND h,LONG,LONG,DWORD,DWORD){if(h==app.banner)++said;},GetCurrentProcessId(),0,WINEVENT_INCONTEXT);assert(hook);
  auto next=std::make_unique<Scan>(*app.scan);SendMessageW(w,ScanDone,0,reinterpret_cast<LPARAM>(next.release()));assert(said==1);
  SendMessageW(w,ScanDone,5,0);assert(said==2&&label(app.banner).find(L"could not be read")!=std::wstring::npos);UnhookWinEvent(hook);
  assert(rescanKey(MSG{nullptr,WM_KEYDOWN,VK_F5,0,0,{}}));ShowWindow(w,SW_HIDE);
 }
 {// Copy dumps says why nothing, or not everything, was copied
  wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);const std::wstring base=std::wstring(temp)+L"fixmere-bsod-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
  assert(CreateDirectoryW(base.c_str(),nullptr));bench_log::settingsFile()=base+L"\\settings.ini"; /* never this PC's own settings */
  bench_log::writeFolder(base+L"\\gone");assert(bench_log::lastFolder()==base+L"\\gone");
  app.message.clear();copyDumps();assert(app.message.find(L"report folder")!=std::wstring::npos);
  bench_log::writeFolder(base);const auto dump=base+L"\\one.dmp";{HANDLE h=CreateFileW(dump.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);DWORD n=0;WriteFile(h,"x",1,&n,nullptr);CloseHandle(h);}
  app.scan->crashes.clear();for(int i=0;i<3;++i){Crash c;c.source=Source::Dump;c.path=dump;app.scan->crashes.push_back(c);} // the second copy meets the first one's name and gets its folder's; the third has no free name
  copyDumps();assert(app.message.find(L"2 dump files copied")!=std::wstring::npos&&app.message.find(L"Windows error 80")!=std::wstring::npos&&app.message.find(L"too large")==std::wstring::npos);
  std::error_code ignored;std::filesystem::remove_all(base,ignored);}
 DestroyWindow(w);ui::cleanup();
}
