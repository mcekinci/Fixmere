// The shared control behaviour every tool relies on: focus after a button is disabled, what screen readers hear, and how pages open.
#include "../src/native_ui.hpp"
#include <cstdio>
#pragma comment(lib,"oleacc.lib")
static int failures=0;
static void check(bool ok,const char* what){if(!ok){++failures;printf("FAIL %s\n",what);}}
static LONG stateOf(HWND w){IAccessible* a=nullptr;VARIANT self{},v{};self.vt=VT_I4;if(FAILED(AccessibleObjectFromWindow(w,DWORD(OBJID_CLIENT),IID_IAccessible,reinterpret_cast<void**>(&a))))return -1;a->get_accState(self,&v);a->Release();return v.vt==VT_I4?v.lVal:-1;}
static std::wstring nameOf(HWND w){IAccessible* a=nullptr;VARIANT self{};self.vt=VT_I4;BSTR s=nullptr;if(FAILED(AccessibleObjectFromWindow(w,DWORD(OBJID_CLIENT),IID_IAccessible,reinterpret_cast<void**>(&a))))return {};a->get_accName(self,&s);a->Release();std::wstring out=s?s:L"";SysFreeString(s);return out;}
static void pump(){MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
static std::wstring file,arguments;
static bool fakeShell(SHELLEXECUTEINFOW& s){file=s.lpFile?s.lpFile:L"";arguments=s.lpParameters?s.lpParameters:L"";return true;}
static int heard=0;
static void CALLBACK onEvent(HWINEVENTHOOK,DWORD,HWND,LONG,LONG,DWORD,DWORD){++heard;}
static LRESULT CALLBACK procedure(HWND w,UINT m,WPARAM a,LPARAM b){return DefWindowProcW(w,m,a,b);}
static int run(){failures=heard=0;
 WNDCLASSW c{};c.lpfnWndProc=procedure;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"SharedUiTest";RegisterClassW(&c);
 HWND w=CreateWindowExW(WS_EX_CONTROLPARENT,c.lpszClassName,L"Shared UI test",WS_OVERLAPPEDWINDOW|WS_VISIBLE,0,0,400,300,nullptr,nullptr,c.hInstance,nullptr);ui::init(w);
 HWND start=ui::button(w,L"Start",1),stop=ui::button(w,L"Stop",2),close=ui::button(w,L"Close",3);
 // Every control of this thread's window can hold the focus while the window is the thread's active one, in front or not.
 SetActiveWindow(w);
 EnableWindow(stop,FALSE);SetFocus(start);
 EnableWindow(start,FALSE);EnableWindow(stop,TRUE);pump();
 check(GetFocus()==stop,"the focus moves to Stop, which is enabled after Start is disabled");
 EnableWindow(start,TRUE);pump();check(GetFocus()==stop,"enabling a button does not move the focus");
 EnableWindow(close,FALSE);pump();check(GetFocus()==stop,"disabling another button does not move the focus");
 SetFocus(w);EnableWindow(close,FALSE);pump();check(GetFocus()==w,"a button that is switched off does not take the focus from the window");
 ui::refocus(start);check(GetFocus()==stop,"after work the focus goes from the window itself to a control that works");
 HWND tabs[]={start,stop,close};EnableWindow(close,TRUE);
 ui::choose(tabs,3,1);
 check(!(stateOf(start)&STATE_SYSTEM_CHECKED)&&(stateOf(stop)&STATE_SYSTEM_CHECKED)&&!(stateOf(close)&STATE_SYSTEM_CHECKED),"only the chosen tab reads as chosen");
 ui::choose(tabs,3,2);SetFocus(close);
 check(!(stateOf(stop)&STATE_SYSTEM_CHECKED)&&(stateOf(close)&(STATE_SYSTEM_CHECKED|STATE_SYSTEM_FOCUSED))==(STATE_SYSTEM_CHECKED|STATE_SYSTEM_FOCUSED),"the state follows the choice and the focus");
 EnableWindow(start,FALSE);check((stateOf(start)&STATE_SYSTEM_UNAVAILABLE)!=0,"a disabled tab reads as unavailable");
 ui::tileState(start,L"Files missing",2);check(nameOf(start)==L"Start. Files missing","a tile says why it cannot open");
 ui::tileState(start,L"",0);check(nameOf(start)==L"Start","a tile without a state has only its name");
 HWND banner=ui::text(w,L"",4);const auto hook=SetWinEventHook(0x8019,0x8019,nullptr,onEvent,GetCurrentProcessId(),0,WINEVENT_OUTOFCONTEXT);
 ui::announce(banner,L"Scan finished");for(int i=0;i<50&&!heard;++i){pump();Sleep(10);}
 check(heard==1&&nameOf(banner)==L"Scan finished","finished work is announced once");UnhookWinEvent(hook);
 SetWindowTextW(banner,L"Scanning");check(nameOf(banner)==L"Scanning","a new text replaces the announced result");
 const auto real=ui::shellRun;ui::shellRun=fakeShell;const auto shell=ui::explorerPath();
 check(shell.size()>13&&shell[1]==L':'&&!_wcsicmp(shell.c_str()+shell.size()-13,L"\\explorer.exe"),"Explorer has its full path");
 check(ui::openOutside(w,L"https://example.com/a b",true)&&file==shell&&arguments==L"\"https://example.com/a b\"","as administrator a page goes through Explorer");
 check(ui::openOutside(w,L"C:\\a.txt",false)&&file==L"C:\\a.txt"&&arguments.empty(),"otherwise it opens directly");
 file.clear();check(!ui::openOutside(w,L"C:\\a\" /x",true)&&file.empty(),"a quote in the target is refused");
 check(ui::showInFolder(w,L"C:\\x y\\b.iso")&&file==shell&&arguments==L"/select,\"C:\\x y\\b.iso\"","a file is shown in its folder");
 ui::shellRun=real;DestroyWindow(w);printf("Shared UI: %d failures\n",failures);return failures?1:0;}
// Another program that takes the front for a moment breaks a focus check; a real error fails every time.
int wmain(){CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);for(int i=0;i<8;++i)if(!run())return 0;return 1;}
