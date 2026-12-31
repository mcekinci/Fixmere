#include "imaging_ui_inert.hpp"
#define IMAGE_UI_START_TEST
#define FIXMERE_READ_ONLY_UI
#include "../src/disk_image_clone.cpp"
#include <map>
#include <iostream>
namespace {
std::map<HWND,int> paints;bool insideScroll=false;int intermediatePaints=0,copyingMoves=0;
LRESULT CALLBACK countPaint(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR){if(m==WM_PAINT){++paints[w];if(insideScroll)++intermediatePaints;}const auto result=DefSubclassProc(w,m,a,b);if(m==WM_WINDOWPOSCHANGING&&insideScroll){const auto p=reinterpret_cast<WINDOWPOS*>(b);if(!(p->flags&SWP_NOREDRAW)||!(p->flags&SWP_NOCOPYBITS))++copyingMoves;}return result;}
BOOL CALLBACK watch(HWND w,LPARAM){SetWindowSubclass(w,countPaint,77,0);return TRUE;}
}
static fs::path reportFixtureFolder;
static bool requestedDocuments=false;
static HRESULT WINAPI reportFolderFixture(REFKNOWNFOLDERID id,DWORD,HANDLE,PWSTR* path){
 requestedDocuments=IsEqualGUID(id,FOLDERID_Documents);
 if(!requestedDocuments)return E_FAIL;
 const auto bytes=(reportFixtureFolder.native().size()+1)*sizeof(wchar_t);
 *path=static_cast<PWSTR>(CoTaskMemAlloc(bytes));
 if(!*path)return E_OUTOFMEMORY;
 memcpy(*path,reportFixtureFolder.c_str(),bytes);
 return S_OK;
}
int main(){const auto fixtureRoot=image_ui_inert::prepare();namingFolder=(fixtureRoot/L"Images").wstring();catalogue::testFile()=(fixtureRoot/L"catalogue.bin").wstring();readHardware=+[]{return std::vector<physical::Disk>{};};keepAwake=image_ui_inert::noAwake;readHardware=+[]{return std::vector<physical::Disk>{};};imageFoldersKey=L"Software\\Fixmere\\ImagingScrollTests";bench_log::key()=imageFoldersKey;ui::awareness();INITCOMMONCONTROLSEX common{sizeof(common),ICC_PROGRESS_CLASS};InitCommonControlsEx(&common);WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=window;cls.lpszClassName=L"FixmereImagingScrollPaintFixture";RegisterClassW(&cls);
 HWND host=CreateWindowW(cls.lpszClassName,L"Fixmere imaging scroll regression fixture",WS_OVERLAPPEDWINDOW|WS_VSCROLL|WS_CLIPCHILDREN,20,20,900,520,nullptr,nullptr,cls.hInstance,nullptr);if(!host)return 2;
 EnumChildWindows(host,watch,0);SetWindowSubclass(host,countPaint,77,0);ShowWindow(host,SW_SHOWNOACTIVATE);RedrawWindow(host,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
 int worst=0,total=0,moved=0;
 for(UINT scale:{96u,144u}){RECT bounds{20,20,20+MulDiv(900,scale,96),20+MulDiv(520,scale,96)};SendMessageW(host,WM_DPICHANGED,MAKELONG(scale,scale),LPARAM(&bounds));RedrawWindow(host,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
 for(int i=0;i<20;++i){paints.clear();const int previous=imageScroll;RECT before{},after{};GetWindowRect(sourceLabel,&before);insideScroll=true;SendMessageW(host,WM_VSCROLL,i<10?SB_LINEDOWN:SB_LINEUP,0);insideScroll=false;GetWindowRect(sourceLabel,&after);if(imageScroll!=previous&&before.top!=after.top)++moved;RedrawWindow(host,nullptr,nullptr,RDW_ALLCHILDREN|RDW_UPDATENOW);for(const auto& entry:paints){worst=std::max(worst,entry.second);total+=entry.second;}}
 }
 const bool visible=bool(GetWindowLongPtrW(verifyBox,GWL_STYLE)&WS_VISIBLE)&&!(GetWindowLongPtrW(targetCombo,GWL_STYLE)&WS_VISIBLE);
 const bool returned=imageScroll==0;
 operation=3;modeChanged(host);ShowWindow(host,SW_SHOWNOACTIVATE);imageLayout(host);
 for(HWND combo:{diskCombo,targetCombo}){
  for(int i=0;i<20;++i){
   const auto label=L"Disk "+std::to_wstring(i);
   SendMessageW(combo,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
  }
  SendMessageW(combo,CB_SETCURSEL,0,0);
  SendMessageW(combo,WM_KEYDOWN,VK_END,0);
  if(SendMessageW(combo,CB_GETCURSEL,0,0)!=19){std::cout<<"FAIL End must select the last disk\n";return 1;}
 }
 SendMessageW(host,WM_VSCROLL,SB_TOP,0);
 for(int i=0;i<4;++i)SendMessageW(targetCombo,WM_MOUSEWHEEL,MAKEWPARAM(0,WORD(short(-30))),0);
 const bool wheel=imageScroll>0;
 SendMessageW(host,WM_VSCROLL,SB_TOP,0);
 SendMessageW(diskCombo,WM_KEYDOWN,VK_NEXT,0);
 const bool keyboard=imageScroll>0;
 reportFixtureFolder=fixtureRoot/L"Images";
 const bool reportFolder=reportStartFolder(false,reportFolderFixture)==reportFixtureFolder&&requestedDocuments;
 DestroyWindow(host);RegDeleteTreeW(HKEY_CURRENT_USER,imageFoldersKey);
 if(!wheel||!keyboard||!reportFolder){std::cout<<"FAIL Clone wheel, keyboard page scroll, or report folder\n";return 1;}
 std::cout<<"Imaging scroll: maximum paints per control per step="<<worst<<", intermediate paints="<<intermediatePaints<<", copying moves="<<copyingMoves<<", moved steps="<<moved<<", total paints="<<total<<'\n';
 if(worst>1||intermediatePaints||copyingMoves||moved!=40||!returned||!visible){std::cout<<"FAIL imaging scroll permits intermediate paints/copies or changes visibility\n";return 1;}std::cout<<"PASS imaging scroll paints at most once per control per step; 100/150% DPI, mocked inventory, no imaging\n";return 0;}

