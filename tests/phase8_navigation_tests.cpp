// Exercise the Fixmere Crash Analyzer sender without starting any installed application.
#define UNICODE
#define _UNICODE
#define NOMINMAX
#define FIXMERE_CRASH_ANALYZER_PREVIEW
#define FIXMERE_CRASH_ANALYZER_FIXTURE
#include "../src/tool_links.hpp"
#include <cassert>
namespace fixture {
using namespace tool_links;
static HWND existing=nullptr;
static bool installed=false,verified=true;
static int answer=IDCANCEL,launches=0,messages=0;
static std::wstring target,arguments;
static std::wstring path(const wchar_t* group,const wchar_t* name){
 assert(!wcscmp(group,L"Support")&&!wcscmp(name,L"FixmereRepair.exe"));
 return target;
}
static bool open(HWND,const std::wstring& file,const std::wstring& args,const std::wstring& name){
 assert(file==target&&name==L"Fixmere Repair");++launches;arguments=args;return true;
}
static HWND find(LPCWSTR name,LPCWSTR){assert(!wcscmp(name,L"FixmereWindowsFixes"));return existing;}
static DWORD attrs(LPCWSTR name){return installed&&name==target?FILE_ATTRIBUTE_NORMAL:INVALID_FILE_ATTRIBUTES;}
static HRESULT WINAPI dialog(const TASKDIALOGCONFIG* c,int* pressed,int*,BOOL*){
 assert(wcsstr(c->pszContent,L"Startup and Recovery"));
 if(!installed)assert(!c->cButtons);
 else assert(c->cButtons==2&&c->nDefaultButton==IDCANCEL&&wcsstr(c->pButtons[0].pszButtonText,L"Review in Fixmere Repair"));
 *pressed=answer;return S_OK;
}
static LRESULT CALLBACK receive(HWND w,UINT m,WPARAM a,LPARAM b){
 if(m!=WM_COPYDATA)return DefWindowProcW(w,m,a,b);
 auto& copy=*reinterpret_cast<COPYDATASTRUCT*>(b);
 assert(copy.dwData==0x57465831&&copy.cbData==sizeof(L"--fix 9046"));
 arguments=static_cast<wchar_t*>(copy.lpData);++messages;return TRUE;
}
static std::wstring root(){return L"fixture";}
static bool pin(const std::wstring&,const std::wstring& file,std::vector<secure_launch::Pin>&,std::wstring& image){
 image=file;return verified;
}
}
#define FindWindowW fixture::find
#define GetFileAttributesW fixture::attrs
#define SetForegroundWindow(w) ((void)0)
#define checked_tools fixture
#define tool_links fixture
#include "../src/fixmere_crash_analyzer.cpp"
#undef tool_links
#undef checked_tools
#undef SetForegroundWindow
#undef GetFileAttributesW
#undef FindWindowW
int main(){
 ui::awareness();
 INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES|ICC_LINK_CLASS};
 InitCommonControlsEx(&common);
 app.preview=evidencePreview=true;
 WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=windowProc;
 cls.lpszClassName=L"Phase8Bsod";assert(RegisterClassW(&cls));
 HWND w=CreateWindowW(cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,720,620,nullptr,nullptr,cls.hInstance,nullptr);
 assert(w&&app.scan);
 ui::taskDialog=fixture::dialog;
 wchar_t exe[32768]{};assert(GetModuleFileNameW(nullptr,exe,32768));fixture::target=exe;
 app.scan->dumpMode=0;app.scan->readiness.repair=true;
 auto review=[&]{SendMessageW(w,WM_COMMAND,MAKEWPARAM(idScanDetails,BN_CLICKED),0);};
 review();fixture::installed=true;review();assert(!fixture::launches&&!fixture::messages);
 fixture::answer=201;review();assert(fixture::launches==1&&fixture::arguments==L"--fix 9046");
 cls.lpszClassName=L"Phase8Fix";cls.lpfnWndProc=fixture::receive;assert(RegisterClassW(&cls));
 fixture::existing=CreateWindowW(cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW,0,0,100,100,nullptr,nullptr,cls.hInstance,nullptr);
 assert(fixture::existing);fixture::arguments.clear();review();
 assert(fixture::launches==1&&fixture::messages==1&&fixture::arguments==L"--fix 9046");
 fixture::verified=false;review();assert(fixture::messages==1&&fixture::launches==2);
 fixture::verified=true;fixture::target+=L".different";review();assert(fixture::messages==1&&fixture::launches==3);
 DestroyWindow(fixture::existing);DestroyWindow(w);ui::cleanup();
}
