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
 {// Copy dumps says why nothing, or not everything, was copied
  wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);const std::wstring base=std::wstring(temp)+L"fixmere-bsod-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
  assert(CreateDirectoryW(base.c_str(),nullptr));SetEnvironmentVariableW(L"LOCALAPPDATA",base.c_str());
  bench_log::writeFolder(base+L"\\gone");assert(bench_log::lastFolder()==base+L"\\gone");
  app.message.clear();copyDumps();assert(app.message.find(L"report folder")!=std::wstring::npos);
  bench_log::writeFolder(base);const auto dump=base+L"\\one.dmp";{HANDLE h=CreateFileW(dump.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);DWORD n=0;WriteFile(h,"x",1,&n,nullptr);CloseHandle(h);}
  app.scan->crashes.clear();for(int i=0;i<2;++i){Crash c;c.source=Source::Dump;c.path=dump;app.scan->crashes.push_back(c);} // the second copy meets the first one's name
  copyDumps();assert(app.message.find(L"1 dump file copied")!=std::wstring::npos&&app.message.find(L"Windows error 80")!=std::wstring::npos&&app.message.find(L"too large")==std::wstring::npos);
  std::error_code ignored;std::filesystem::remove_all(base,ignored);}
 DestroyWindow(w);ui::cleanup();
}
