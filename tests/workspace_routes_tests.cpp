#define UNICODE
#define _UNICODE
#include <windows.h>
#include <cwchar>
static bool missing=false;
static DWORD WINAPI fixtureAttributes(LPCWSTR path){
 if(wcsstr(path,L"FixmereJob.exe"))return missing?INVALID_FILE_ATTRIBUTES:FILE_ATTRIBUTE_NORMAL;
 return GetFileAttributesW(path);
}
#define GetFileAttributesW fixtureAttributes
#define wWinMain UnusedHomeMain
#include "../src/fixmere_home.cpp"
#undef wWinMain
#undef GetFileAttributesW
#include <cassert>
#include <iostream>
int main(){
 ui::awareness();INITCOMMONCONTROLSEX c{sizeof(c),ICC_STANDARD_CLASSES|ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&c);
 WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=proc;wc.lpszClassName=L"Fixmere.NativeRouteFixture";RegisterClassW(&wc);
 preview=true;HWND window=CreateWindowW(wc.lpszClassName,L"Fixmere",WS_OVERLAPPEDWINDOW,0,0,1000,800,nullptr,nullptr,wc.hInstance,nullptr);assert(window);
 preview=false;shellRun=fakeShell;
 auto reset=[](){probe=Probe{};noticeText.clear();};
 reset();activate(window,8);assert(probe.shell==1&&probe.params==L"--page log"&&wcsstr(probe.file.c_str(),L"FixmereJob.exe"));
 reset();dispatchFeature(window,*workspace::find(2839));assert(probe.shell==1&&probe.params==L"--page log");
 reset();dispatchFeature(window,*workspace::find(57664));assert(probe.shell==1&&probe.params==L"--page about");
 reset();SendMessageW(window,WM_COMMAND,35,0);assert(probe.shell==1&&probe.params==L"--page about");
 reset();activate(window,9);assert(probe.shell==1&&probe.params==L"--page preferences"); // the duplicate menu item (37) was removed in .19
 {ui::shellRun=fakeShell;const auto guide=fullPath(L"Fixmere-Help.html");reset();SendMessageW(window,WM_COMMAND,31,0);
  assert(probe.shell==1&&(ui::elevated()?probe.file==ui::explorerPath()&&probe.params==L"\""+guide+L"\"":probe.file==guide));}
 for(int id:{2817,2818}){reset();dispatchFeature(window,*workspace::find(id));assert(probe.shell==1&&probe.file==ui::explorerPath()&&!probe.params.empty());} // Windows' own Explorer, by its full path
 for(int id:{113,114}){
  reset();SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),0);
  assert(probe.shell==0&&noticeText.empty());
 }
 missing=true;reset();activate(window,8);assert(probe.shell==0&&noticeText.find(L"missing")!=std::wstring::npos);
 reset();SendMessageW(window,WM_COMMAND,35,0);assert(probe.shell==0&&noticeText.find(L"missing")!=std::wstring::npos);
 reset();activate(window,9);assert(probe.shell==0&&noticeText.find(L"missing")!=std::wstring::npos);
 preview=true;DestroyWindow(window);
 std::cout<<"PASS native Event Log and About dispatch arguments; missing native binary never falls back; no tool launched\n";
}
