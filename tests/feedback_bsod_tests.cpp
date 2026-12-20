// Capture the actual text rectangle used for the security product warning.
#define FIXMERE_CRASH_ANALYZER_PREVIEW
#define FIXMERE_CRASH_ANALYZER_FIXTURE
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <cwchar>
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
 DestroyWindow(w);ui::cleanup();
}
