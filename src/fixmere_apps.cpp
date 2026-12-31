// Fixmere Apps: tick programs, copy the WinGet commands and paste them into PowerShell. Fixmere itself installs nothing.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <atomic>
#include <filesystem>
#include <thread>
#include "native_ui.hpp"
#include "atomic_text_save.hpp"
#include "fixmere_apps_core.hpp"
#ifndef FIXMERE_APPS_TEST
#include "fixmere_uninstaller_live.hpp"
#endif
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"windowscodecs.lib")
#pragma comment(lib,"advapi32.lib")
namespace {
using namespace fixmere_apps;
enum {OpenId=101,SaveId=102,SearchId=103,ClearId=104,CategoryId=105,ListId=106,CommandsId=107,CopyId=108,ShowId=109,HelpId=110,SummaryId=111,StepsId=112,QuickId=120};
constexpr UINT InstalledReady=WM_APP+1;constexpr UINT_PTR WheelTimer=21;constexpr int LogosResource=200;
struct State {
 HWND window=nullptr,heading=nullptr,subtitle=nullptr,open=nullptr,save=nullptr,search=nullptr,quickLabel=nullptr,clear=nullptr,categories=nullptr,list=nullptr,commands=nullptr,copy=nullptr,show=nullptr,help=nullptr,summary=nullptr,steps=nullptr,nothing=nullptr;
 std::vector<HWND> quick;Selection chosen,installed;std::thread worker;std::wstring note;bool copied=false,filling=false;HBITMAP logos=nullptr;int logoSize=0,wheelLeft=0,wheelRest=0;
} app;
std::vector<std::wstring> programNames(){std::vector<std::wstring> out;
#ifndef FIXMERE_APPS_TEST
 for(auto& p:fixmere_uninstaller_live::programs())if(!p.uninstallerMissing)out.push_back(p.name);
 HKEY store=nullptr;if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages",0,KEY_READ,&store)==ERROR_SUCCESS){
  wchar_t name[256];for(DWORD i=0,n=256;RegEnumKeyExW(store,i,name,&n,nullptr,nullptr,nullptr,nullptr)==ERROR_SUCCESS;++i,n=256){const std::wstring full=name;out.push_back(full.substr(0,full.find(L'_')));}RegCloseKey(store);}
#endif
 return out;}
// All logos sit on one sheet. It is scaled once for this screen, so a card only copies its own square.
void loadLogos(){const int size=ui::d(32);if(app.logos&&app.logoSize==size)return;if(app.logos)DeleteObject(app.logos);app.logos=nullptr;app.logoSize=size;
 using Microsoft::WRL::ComPtr;const HMODULE self=GetModuleHandleW(nullptr);const HRSRC found=FindResourceW(self,MAKEINTRESOURCEW(LogosResource),RT_RCDATA);if(!found)return;
 const HGLOBAL held=LoadResource(self,found);const DWORD bytes=SizeofResource(self,found);auto* data=held?static_cast<BYTE*>(LockResource(held)):nullptr;if(!data)return;
 ComPtr<IWICImagingFactory> factory;ComPtr<IWICStream> stream;ComPtr<IWICBitmapDecoder> decoder;ComPtr<IWICBitmapFrameDecode> frame;ComPtr<IWICFormatConverter> pixels;ComPtr<IWICBitmapScaler> scaled;UINT w=0,h=0;
 if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))||FAILED(factory->CreateStream(&stream))||FAILED(stream->InitializeFromMemory(data,bytes))||
  FAILED(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder))||FAILED(decoder->GetFrame(0,&frame))||FAILED(frame->GetSize(&w,&h))||
  FAILED(factory->CreateFormatConverter(&pixels))||FAILED(pixels->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))return;
 w=w/LogoCell*size;h=h/LogoCell*size;if(!w||!h||FAILED(factory->CreateBitmapScaler(&scaled))||FAILED(scaled->Initialize(pixels.Get(),w,h,WICBitmapInterpolationModeFant)))return;
 BITMAPINFO info{};info.bmiHeader={sizeof(info.bmiHeader),LONG(w),-LONG(h),1,32,BI_RGB,0,0,0,0,0};void* bits=nullptr;HBITMAP made=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);if(!made)return;
 if(FAILED(scaled->CopyPixels(nullptr,w*4,w*4*h,static_cast<BYTE*>(bits)))){DeleteObject(made);return;}app.logos=made;}
void drawLogo(HDC dc,size_t i,int x,int y){if(!app.logos)return;HDC from=CreateCompatibleDC(dc);auto old=SelectObject(from,app.logos);const int s=app.logoSize;
 GdiAlphaBlend(dc,x,y,s,s,from,int(i)%LogoColumns*s,int(i)/LogoColumns*s,s,s,BLENDFUNCTION{AC_SRC_OVER,0,255,AC_SRC_ALPHA});SelectObject(from,old);DeleteDC(from);}
int count(){return int(app.chosen.count());}
std::wstring appCount(int n){return std::to_wstring(n)+(n==1?L" app":L" apps");}
std::wstring summaryText(){const int n=count();if(app.copied)return L"Copied. "+appCount(n)+(n==1?L" is":L" are")+L" ready to paste.\n"+app.note+(app.note.empty()?L"":L" ")+L"Terminal (Admin) asks only once, but a few apps refuse it.";
 return (n?appCount(n)+L" selected":std::wstring(L"No apps selected"))+L"\n"+app.note+(app.note.empty()?L"":L" ")+(n?L"These commands accept each app's licence for you.":L"Tick apps, or start with a quick pick.");}
void layout();
void sync(){const int n=count();SetWindowTextW(app.summary,summaryText().c_str());InvalidateRect(app.summary,nullptr,FALSE);
 SetWindowTextW(app.commands,n?commands(app.chosen).c_str():L"The commands appear here.");EnableWindow(app.copy,n>0);EnableWindow(app.save,n>0);EnableWindow(app.clear,n>0);
 SetWindowTextW(app.copy,app.copied?L"Copy again":L"Copy commands");
 for(HWND c:{app.show,app.help,app.steps})ShowWindow(c,app.copied?SW_SHOWNA:SW_HIDE);ShowWindow(app.commands,app.copied?SW_HIDE:SW_SHOWNA);layout();}
int appAt(int item){LVITEMW it{};it.mask=LVIF_PARAM;it.iItem=item;return ListView_GetItem(app.list,&it)?int(it.lParam):-1;}
void showChecks(){app.filling=true;const int n=ListView_GetItemCount(app.list);for(int i=0;i<n;++i){const int a=appAt(i);if(a>=0&&!apps[size_t(a)].page)ListView_SetCheckState(app.list,i,app.chosen[size_t(a)]);}app.filling=false;}
void changed(){app.copied=false;app.note.clear();sync();}
std::wstring itemText(size_t i){auto t=std::wstring(apps[i].name)+L", "+apps[i].about;if(app.installed[i])t+=L", installed";if(apps[i].page)t+=L", opens the maker's page";return t;}
void fill(){wchar_t search[128]{};GetWindowTextW(app.search,search,128);const bool all=!trimmed(search).empty();const int category=all?-1:int(SendMessageW(app.categories,LB_GETCURSEL,0,0))-1;
 app.filling=true;SendMessageW(app.list,WM_SETREDRAW,FALSE,0);ListView_DeleteAllItems(app.list);int row=0;
 for(size_t i=0;i<apps.size();++i){if((category>=0&&apps[i].category!=category)||!matches(apps[i],search))continue;auto text=itemText(i);
  LVITEMW it{};it.mask=LVIF_TEXT|LVIF_PARAM|LVIF_GROUPID;it.iItem=row;it.pszText=text.data();it.lParam=LPARAM(i);it.iGroupId=apps[i].category;const int at=ListView_InsertItem(app.list,&it);if(at<0)continue;++row;
  if(apps[i].page)ListView_SetItemState(app.list,at,0,LVIS_STATEIMAGEMASK);}
 app.filling=false;showChecks();SendMessageW(app.list,WM_SETREDRAW,TRUE,0);InvalidateRect(app.list,nullptr,TRUE);app.wheelLeft=0;ShowWindow(app.list,row?SW_SHOWNA:SW_HIDE);ShowWindow(app.nothing,row?SW_HIDE:SW_SHOWNA);} // the list would paint over the text
void tiles(){RECT r{};GetClientRect(app.list,&r);RECT whole{};GetWindowRect(app.list,&whole);const int width=std::max(1,int(whole.right-whole.left)-ui::scrollbarWidth(app.list)-ui::d(4)),columns=std::max(1,width/ui::d(268));
 LVTILEVIEWINFO v{sizeof(v)};v.dwMask=LVTVIM_TILESIZE|LVTVIM_COLUMNS;v.dwFlags=LVTVIF_FIXEDSIZE;v.sizeTile={width/columns,ui::d(64)};v.cLines=0;ListView_SetTileViewInfo(app.list,&v);}
// Fixmere runs as administrator; Explorer opens the page so the browser does not.
bool openUrl(const wchar_t* url){return ui::openOutside(app.window,url);}
void openPage(size_t i){if(!openUrl(apps[i].page))ui::notify(app.window,L"Fixmere Apps",L"The page could not be opened",apps[i].page);}
void drawCard(HDC dc,int item){const int a=appAt(item);if(a<0)return;const auto i=size_t(a);const App& it=apps[i];RECT r{};ListView_GetItemRect(app.list,item,&r,LVIR_BOUNDS);
 const COLORREF ground=ui::tokenColor(ui::ground,COLOR_WINDOW);HBRUSH back=CreateSolidBrush(ground);FillRect(dc,&r,back);DeleteObject(back);
 const bool on=app.chosen[i],hot=ListView_GetHotItem(app.list)==item,focus=GetFocus()==app.list&&(ListView_GetItemState(app.list,item,LVIS_FOCUSED)&LVIS_FOCUSED)&&!(SendMessageW(app.list,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
 InflateRect(&r,-ui::d(4),-ui::d(4));const COLORREF fill=ui::highContrast?GetSysColor(COLOR_WINDOW):on?ui::tintAccent():hot?RGB(251,253,255):ui::white;
 ui::roundRect(dc,r,ui::d(10),fill,ui::highContrast?GetSysColor(on||focus?COLOR_HIGHLIGHT:COLOR_WINDOWTEXT):on||focus?ui::accent:hot?RGB(140,172,204):ui::hairline(),focus?2.f:1.f);
 const int mid=(r.top+r.bottom)/2;RECT box{r.left+ui::d(12),mid-ui::d(9),r.left+ui::d(30),mid+ui::d(9)};
 if(!it.page){ui::roundRect(dc,box,ui::d(5),on?ui::tokenColor(ui::accent,COLOR_HIGHLIGHT):ui::tokenColor(ui::white,COLOR_WINDOW),on?CLR_NONE:ui::controlEdge(),1.4f);if(on)ui::glyph(dc,box,0xE73E,ui::tokenColor(RGB(255,255,255),COLOR_HIGHLIGHTTEXT),11);}
 drawLogo(dc,i,r.left+ui::d(40),mid-app.logoSize/2);
 RECT t{r.left+ui::d(82),r.top,r.right-ui::d(10),r.bottom},chip{};SetBkMode(dc,TRANSPARENT);
 if(it.page){RECT g{t.right-ui::d(20),t.top,t.right,t.bottom};ui::glyph(dc,g,0xE8A7,ui::tokenColor(ui::accent,COLOR_HOTLIGHT),14);t.right-=ui::d(26);}
 else if(app.installed[i]){chip={t.right-ui::d(84),mid-ui::d(20),t.right,mid};ui::chip(dc,chip,L"Installed",1);}
 auto old=SelectObject(dc,ui::strong);SetTextColor(dc,ui::tokenColor(ui::ink,COLOR_WINDOWTEXT));RECT n{t.left,mid-ui::d(19),chip.left?chip.left-ui::d(6):t.right,mid+ui::d(1)};DrawTextW(dc,it.name,-1,&n,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
 SelectObject(dc,ui::captionFont);SetTextColor(dc,ui::tokenColor(ui::muted,COLOR_WINDOWTEXT));RECT s{t.left,mid+ui::d(1),t.right,mid+ui::d(19)};DrawTextW(dc,it.page?L"Get it from the maker":it.about,-1,&s,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);}
LRESULT listDraw(NMLVCUSTOMDRAW* c){
 if(c->nmcd.dwDrawStage==CDDS_PREPAINT){if(c->dwItemType!=LVCDI_GROUP)return CDRF_NOTIFYITEMDRAW;
  RECT r=c->rcText;const int g=int(c->nmcd.dwItemSpec);if(g<0||g>=int(categories.size()))return CDRF_DODEFAULT;HBRUSH back=CreateSolidBrush(ui::tokenColor(ui::ground,COLOR_WINDOW));RECT whole=c->nmcd.rc;UnionRect(&whole,&whole,&r);FillRect(c->nmcd.hdc,&whole,back);DeleteObject(back);
  auto old=SelectObject(c->nmcd.hdc,ui::section);SetBkMode(c->nmcd.hdc,TRANSPARENT);SetTextColor(c->nmcd.hdc,ui::tokenColor(ui::ink,COLOR_WINDOWTEXT));r.left=whole.left+ui::d(5);r.right=whole.right;DrawTextW(c->nmcd.hdc,categories[size_t(g)],-1,&r,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);SelectObject(c->nmcd.hdc,old);return CDRF_SKIPDEFAULT;}
 if(c->nmcd.dwDrawStage==CDDS_ITEMPREPAINT){if(c->dwItemType==LVCDI_GROUP)return CDRF_DODEFAULT;drawCard(c->nmcd.hdc,int(c->nmcd.dwItemSpec));return CDRF_SKIPDEFAULT;}
 return CDRF_DODEFAULT;}
// The wheel glides instead of jumping; Windows' own "no animation" setting is respected.
LRESULT CALLBACK listScroll(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR){
 if(m==WM_MOUSEWHEEL&&!(LOWORD(a)&MK_CONTROL)){UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);const int delta=-GET_WHEEL_DELTA_WPARAM(a)*(lines==WHEEL_PAGESCROLL?ui::d(300):int(std::min(lines,20u))*ui::d(28))+app.wheelRest;app.wheelRest=delta%WHEEL_DELTA;
  const int move=delta/WHEEL_DELTA;if((move<0)!=(app.wheelLeft<0))app.wheelLeft=0;app.wheelLeft+=move;if(ui::glideOn())SetTimer(w,WheelTimer,10,nullptr);else{ListView_Scroll(w,0,app.wheelLeft);app.wheelLeft=0;}return 0;}
 if(m==WM_MOUSEWHEEL)return 0; // Ctrl+wheel would switch the list to another view
 if(m==WM_TIMER&&a==WheelTimer){const int step=ui::glideStep(0,app.wheelLeft);SCROLLINFO was{sizeof(was),SIF_POS},now{sizeof(now),SIF_POS};GetScrollInfo(w,SB_VERT,&was);if(step)ListView_Scroll(w,0,step);GetScrollInfo(w,SB_VERT,&now);app.wheelLeft-=step;if(!app.wheelLeft||was.nPos==now.nPos){app.wheelLeft=0;KillTimer(w,WheelTimer);}return 0;}
 if(m==WM_NCDESTROY)RemoveWindowSubclass(w,listScroll,id);
 return DefSubclassProc(w,m,a,b);}
void toggle(int item){const int a=appAt(item);if(a<0)return;if(apps[size_t(a)].page)openPage(size_t(a));else ListView_SetCheckState(app.list,item,!app.chosen[size_t(a)]);}
void add(const Selection& more,const wchar_t* from){const auto fresh=(more&~app.chosen).count();app.chosen|=more;showChecks();InvalidateRect(app.list,nullptr,FALSE);app.copied=false;app.note=fresh?L"Added "+appCount(int(fresh))+L" from "+from+L".":std::wstring(L"Every app in ")+from+L" was already selected.";sync();}
bool copyText(const std::wstring& text){const size_t bytes=(text.size()+1)*sizeof(wchar_t);HGLOBAL h=GlobalAlloc(GMEM_MOVEABLE,bytes);void* p=h?GlobalLock(h):nullptr;if(!p){if(h)GlobalFree(h);return false;}memcpy(p,text.c_str(),bytes);GlobalUnlock(h);
 bool open=false;for(int i=0;i<10&&!(open=OpenClipboard(app.window)!=FALSE);++i)Sleep(20);const bool ok=open&&EmptyClipboard()&&SetClipboardData(CF_UNICODETEXT,h);if(open)CloseClipboard();if(!ok)GlobalFree(h);return ok;}
void copyCommands(){if(!count())return;if(!copyText(commands(app.chosen))){ui::notify(app.window,L"Fixmere Apps",L"The commands could not be copied",L"Another program is using the clipboard. Try again.");return;}app.note.clear();app.copied=true;sync();}
bool pick(bool save,std::wstring& path){wchar_t file[32768]=L"";if(save)wcscpy_s(file,L"Fixmere apps.txt");OPENFILENAMEW o{sizeof(o)};o.hwndOwner=app.window;o.lpstrFile=file;o.nMaxFile=32768;o.lpstrFilter=L"App set (*.txt)\0*.txt\0\0";o.lpstrDefExt=L"txt";
 o.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_HIDEREADONLY|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);if(!(save?GetSaveFileNameW(&o):GetOpenFileNameW(&o)))return false;path=file;return true;}
bool readFile(const std::wstring& path,std::wstring& out){const HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);if(f==INVALID_HANDLE_VALUE)return false;
 LARGE_INTEGER size{};std::string bytes;DWORD got=0;bool ok=GetFileSizeEx(f,&size)&&size.QuadPart<=65536;if(ok){bytes.resize(size_t(size.QuadPart));ok=ReadFile(f,bytes.data(),DWORD(bytes.size()),&got,nullptr)&&got==bytes.size();}CloseHandle(f);if(!ok)return false;
 if(bytes.size()>=2&&bytes[0]=='\xFF'&&bytes[1]=='\xFE'){out.assign(bytes.size()/2,L'\0');memcpy(out.data(),bytes.data(),out.size()*2);return true;} // Notepad's "Unicode"
 const int n=bytes.empty()?0:MultiByteToWideChar(CP_UTF8,0,bytes.data(),int(bytes.size()),nullptr,0);out.assign(size_t(n),L'\0');if(n)MultiByteToWideChar(CP_UTF8,0,bytes.data(),int(bytes.size()),out.data(),n);return true;}
void openSet(const std::wstring& path){std::wstring text;if(!readFile(path,text)){ui::notify(app.window,L"Fixmere Apps",L"This set could not be read",L"Choose a text file made with Save set. It can be at most 64 KB.");return;}
 const auto set=readSet(text);if(set.chosen.none()){ui::notify(app.window,L"Fixmere Apps",L"No known apps in this file",L"A set has one WinGet package ID per line.");return;}
 app.chosen=set.chosen;showChecks();InvalidateRect(app.list,nullptr,FALSE);app.copied=false;app.note=L"Set opened."+(set.skipped?L" Skipped "+std::to_wstring(set.skipped)+(set.skipped==1?L" line that is":L" lines that are")+L" not in Fixmere's list.":std::wstring());sync();}
bool writeSetTo(const std::wstring& path){if(!atomic_text_save::save(path,writeSet(app.chosen)))return false;app.note=L"Set saved: "+std::filesystem::path(path).filename().wstring()+L".";sync();return true;} // the copied commands are still the same, so the paste steps stay
void saveSet(){std::wstring path;if(pick(true,path)&&!writeSetTo(path))ui::notify(app.window,L"Fixmere Apps",L"The set could not be saved",L"Check that the drive is connected and not write-protected.");}
void wingetHelp(){enum{Get=200};if(ui::ask(app.window,L"Fixmere Apps",L"If PowerShell does not know winget",L"WinGet is part of Microsoft's App Installer. It needs Windows 10 version 1809 or later. On a new PC it can take a few minutes after the first sign-in before it is ready.\n\nIf it stays missing, get App Installer from Microsoft.",L"",{Get,L"Open Microsoft's page"},L"Close")==Get)
 openUrl(L"https://apps.microsoft.com/detail/9nblggh4nns1");}
void drawSummary(DRAWITEMSTRUCT* q){RECT r=q->rcItem;HBRUSH b=CreateSolidBrush(ui::tokenColor(ui::white,COLOR_WINDOW));FillRect(q->hDC,&r,b);DeleteObject(b);const auto text=summaryText();const auto cut=text.find(L'\n');SetBkMode(q->hDC,TRANSPARENT);
 if(app.copied){RECT g{r.left,r.top+ui::d(3),r.left+ui::d(34),r.top+ui::d(37)};ui::roundRect(q->hDC,g,ui::d(17),ui::tokenColor(RGB(19,102,58),COLOR_HIGHLIGHT),CLR_NONE);ui::glyph(q->hDC,g,0xE73E,ui::tokenColor(RGB(255,255,255),COLOR_HIGHLIGHTTEXT),15);r.left=g.right+ui::d(12);}
 auto old=SelectObject(q->hDC,ui::section);SetTextColor(q->hDC,ui::tokenColor(ui::ink,COLOR_WINDOWTEXT));RECT a{r.left,r.top,r.right,r.top+ui::d(22)};DrawTextW(q->hDC,text.c_str(),int(cut),&a,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
 SelectObject(q->hDC,ui::captionFont);SetTextColor(q->hDC,ui::tokenColor(ui::muted,COLOR_WINDOWTEXT));RECT c{r.left,a.bottom,r.right,r.top+ui::d(40)};DrawTextW(q->hDC,text.c_str()+cut+1,-1,&c,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(q->hDC,old);}
constexpr const wchar_t* Steps[3][2]={{L"Open PowerShell",L"Right-click Start > Terminal"},{L"Paste",L"Ctrl+V, then Paste anyway"},{L"Press Enter",L"Say Yes if the taskbar blinks"}};
void drawSteps(DRAWITEMSTRUCT* q){RECT r=q->rcItem;HBRUSH b=CreateSolidBrush(ui::tokenColor(ui::white,COLOR_WINDOW));FillRect(q->hDC,&r,b);DeleteObject(b);const int gap=ui::d(10),width=(r.right-r.left-2*gap)/3;SetBkMode(q->hDC,TRANSPARENT);
 for(int i=0;i<3;++i){RECT c{r.left+i*(width+gap),r.top,r.left+i*(width+gap)+width,r.bottom};ui::roundRect(q->hDC,c,ui::d(9),ui::tintSoft(),ui::hairline());const int mid=(c.top+c.bottom)/2;
  RECT n{c.left+ui::d(12),mid-ui::d(13),c.left+ui::d(38),mid+ui::d(13)};ui::roundRect(q->hDC,n,ui::d(13),ui::tokenColor(ui::accent,COLOR_HIGHLIGHT),CLR_NONE);auto old=SelectObject(q->hDC,ui::strong);SetTextColor(q->hDC,ui::tokenColor(RGB(255,255,255),COLOR_HIGHLIGHTTEXT));DrawTextW(q->hDC,std::to_wstring(i+1).c_str(),1,&n,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
  SetTextColor(q->hDC,ui::tokenColor(ui::ink,COLOR_WINDOWTEXT));RECT t{n.right+ui::d(10),mid-ui::d(19),c.right-ui::d(8),mid+ui::d(1)};DrawTextW(q->hDC,Steps[i][0],-1,&t,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
  SelectObject(q->hDC,ui::captionFont);SetTextColor(q->hDC,ui::tokenColor(ui::muted,COLOR_WINDOWTEXT));RECT s{t.left,mid+ui::d(1),t.right,mid+ui::d(19)};DrawTextW(q->hDC,Steps[i][1],-1,&s,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);SelectObject(q->hDC,old);}}
void drawCategory(DRAWITEMSTRUCT* q){if(int(q->itemID)<0)return;RECT r=q->rcItem;const bool on=(q->itemState&ODS_SELECTED)!=0;HBRUSH b=CreateSolidBrush(ui::tokenColor(ui::white,COLOR_WINDOW));FillRect(q->hDC,&r,b);DeleteObject(b);
 InflateRect(&r,0,-ui::d(1));if(on)ui::roundRect(q->hDC,r,ui::d(7),ui::tokenColor(ui::tintAccent(),COLOR_HIGHLIGHT),CLR_NONE);const int c=int(q->itemID)-1;static const wchar_t glyphs[]={0xE71D,0xE774,0xE8BD,0xE943,0xE8A5,0xE7FC,0xE8A9,0xE8B2,0xE90F,0xE753,0xE74C,0xE770};
 const COLORREF text=on?ui::tokenColor(ui::accent,COLOR_HIGHLIGHTTEXT):ui::tokenColor(ui::ink,COLOR_WINDOWTEXT);RECT g{r.left+ui::d(8),r.top,r.left+ui::d(30),r.bottom};ui::glyph(q->hDC,g,glyphs[size_t(c+1)%std::size(glyphs)],text,14);
 const auto n=c<0?ptrdiff_t(apps.size()):std::count_if(apps.begin(),apps.end(),[c](const App& a){return a.category==c;});SetBkMode(q->hDC,TRANSPARENT);auto old=SelectObject(q->hDC,ui::captionFont);SetTextColor(q->hDC,on?text:ui::tokenColor(ui::muted,COLOR_WINDOWTEXT));
 RECT k{r.right-ui::d(40),r.top,r.right-ui::d(10),r.bottom};DrawTextW(q->hDC,std::to_wstring(n).c_str(),-1,&k,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);SelectObject(q->hDC,on?ui::strong:ui::body);SetTextColor(q->hDC,text);
 RECT t{g.right+ui::d(8),r.top,k.left,r.bottom};DrawTextW(q->hDC,c<0?L"All apps":categories[size_t(c)],-1,&t,DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(q->hDC,old);if((q->itemState&ODS_FOCUS)&&!(q->itemState&ODS_NOFOCUSRECT))DrawFocusRect(q->hDC,&r);}
void layout(){if(!app.nothing)return;RECT c{};GetClientRect(app.window,&c);const int w=MulDiv(c.right,96,int(ui::dpi)),h=MulDiv(c.bottom,96,int(ui::dpi));ui::clearCards(app.window);
 const bool low=h<640;int x=w-24;for(HWND b:{app.save,app.open}){const int bw=ui::fitButton(b);x-=bw;ui::place(b,x,20,bw,34);x-=8;}
 ui::place(ui::brandControl,24,16,40,40);ui::place(app.heading,80,10,x-80,34);ui::place(app.subtitle,80,44,x-80,22);
 const int y=78;int right=w-24;const int cw=ui::fitButton(app.clear);right-=cw;ui::place(app.clear,right,y,cw,34);int quick=0;for(HWND b:app.quick)quick+=ui::fitButton(b)+6;const int label=ui::labelWidth(app.quickLabel);
 const bool named=right-24-quick-label-20>=170;const int field=std::clamp(right-24-quick-(named?label+8:0)-20,120,300);ui::place(app.search,24,y,field,34);int qx=24+field+12;ShowWindow(app.quickLabel,named?SW_SHOWNA:SW_HIDE);if(named){ui::place(app.quickLabel,qx,y+8,label,20);qx+=label+8;}
 for(HWND b:app.quick){const int bw=ui::fitButton(b);ui::place(b,qx,y,bw,34);qx+=bw+6;}
 const int box=app.copied?54:low?36:72,panel=box+74,top=y+46,bottom=h-20-panel,side=228;
 ui::card(app.window,24,top,side,bottom-12-top);ui::place(app.categories,30,top+6,side-12,bottom-24-top);
 ui::place(app.list,24+side+8,top,w-24-side-8-18,bottom-12-top);ui::place(app.nothing,24+side+40,top+40,w-side-120,24);tiles();
 ui::card(app.window,24,bottom,w-48,panel);x=w-40;for(HWND b:{app.copy,app.show,app.help}){if(b!=app.copy&&!app.copied)continue;const int bw=ui::fitButton(b)+(b==app.copy?12:0);x-=bw;ui::place(b,x,bottom+14,bw,36);x-=8;}
 ui::place(app.summary,40,bottom+12,x-48,40);ui::place(app.commands,40,bottom+60,w-80,box);ui::place(app.steps,40,bottom+60,w-80,box);ui::laidOut(app.window);}
void restyle(){ListView_SetBkColor(app.list,ui::tokenColor(ui::ground,COLOR_WINDOW));SendMessageW(app.categories,LB_SETITEMHEIGHT,0,ui::d(31));loadLogos();layout();}
LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b){if(LRESULT painted=0;ui::paintSurface(w,m,painted))return painted;
 switch(m){
 case WM_CREATE:{app.window=w;SetPropW(w,L"FixmereCanvas",(HANDLE)1);ui::init(w);ui::surface(w);const HINSTANCE self=GetModuleHandleW(nullptr);
  app.heading=ui::canvasText(w,L"Fixmere Apps",1,ui::title);app.subtitle=ui::canvasText(w,L"Tick apps, copy the commands and paste them into PowerShell.",2);ui::secondary(app.subtitle);
  app.open=ui::glyphButton(w,L"Open set",OpenId,0xE838);app.save=ui::glyphButton(w,L"Save set",SaveId,0xE74E);
  app.search=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,1,1,w,(HMENU)SearchId,self,nullptr);SendMessageW(app.search,WM_SETFONT,(WPARAM)ui::body,FALSE);SendMessageW(app.search,EM_SETLIMITTEXT,100,0);ui::field(app.search);ui::cue(app.search,L"Search apps");
  app.quickLabel=ui::canvasText(w,L"Quick picks",3);ui::secondary(app.quickLabel);int q=0;for(auto& s:quickPicks())app.quick.push_back(ui::button(w,s.name,QuickId+q++));app.clear=ui::button(w,L"Clear selection",ClearId);
  app.categories=CreateWindowExW(0,L"LISTBOX",L"Categories",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT,0,0,1,1,w,(HMENU)CategoryId,self,nullptr);SendMessageW(app.categories,WM_SETFONT,(WPARAM)ui::body,FALSE);
  SendMessageW(app.categories,LB_ADDSTRING,0,(LPARAM)L"All apps");for(auto name:categories)SendMessageW(app.categories,LB_ADDSTRING,0,(LPARAM)name);SendMessageW(app.categories,LB_SETCURSEL,0,0);
  app.list=CreateWindowExW(0,WC_LISTVIEWW,L"Apps",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_SHAREIMAGELISTS|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_AUTOARRANGE,0,0,1,1,w,(HMENU)ListId,self,nullptr);if(!app.list)return -1;SendMessageW(app.list,WM_SETFONT,(WPARAM)ui::body,FALSE);
  ListView_SetExtendedListViewStyle(app.list,LVS_EX_DOUBLEBUFFER|LVS_EX_CHECKBOXES);ListView_SetView(app.list,LV_VIEW_TILE);ListView_EnableGroupView(app.list,TRUE);SetWindowSubclass(app.list,listScroll,22,0);
  for(size_t i=0;i<categories.size();++i){LVGROUP g{};g.cbSize=sizeof(g);g.mask=LVGF_HEADER|LVGF_GROUPID;g.pszHeader=const_cast<wchar_t*>(categories[i]);g.iGroupId=int(i);ListView_InsertGroup(app.list,-1,&g);}
  app.summary=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,w,(HMENU)SummaryId,self,nullptr);
  app.commands=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|ES_AUTOHSCROLL,0,0,1,1,w,(HMENU)CommandsId,self,nullptr);SendMessageW(app.commands,WM_SETFONT,(WPARAM)ui::captionFont,FALSE);SendMessageW(app.commands,EM_SETLIMITTEXT,0,0);ui::plain(app.commands);ui::autoScroll(app.commands);
  app.steps=CreateWindowW(L"STATIC",L"1. Open PowerShell. 2. Paste with Ctrl+V. 3. Press Enter.",WS_CHILD|SS_OWNERDRAW,0,0,1,1,w,(HMENU)StepsId,self,nullptr);
  app.help=ui::button(w,L"WinGet missing?",HelpId);app.show=ui::button(w,L"Show commands",ShowId);app.copy=ui::button(w,L"Copy commands",CopyId,true);
  app.nothing=ui::canvasText(w,L"No app matches your search.",4);ShowWindow(app.nothing,SW_HIDE);SetWindowPos(app.nothing,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
  restyle();SendMessageW(app.categories,LB_SETTOPINDEX,0,0);fill();sync();
  app.worker=std::thread([w]{auto* found=new Selection(installed(programNames()));if(!PostMessageW(w,InstalledReady,0,LPARAM(found)))delete found;});return 0;}
 case InstalledReady:{std::unique_ptr<Selection> found(reinterpret_cast<Selection*>(b));app.installed=*found;const int n=ListView_GetItemCount(app.list);for(int i=0;i<n;++i){const int at=appAt(i);if(at>=0&&app.installed[size_t(at)]){auto t=itemText(size_t(at));ListView_SetItemText(app.list,i,0,t.data());}}InvalidateRect(app.list,nullptr,FALSE);return 0;}
 case WM_SIZE:if(a!=SIZE_MINIMIZED)layout();return 0;
 case WM_GETMINMAXINFO:{const POINT p=ui::minimumTrack(w,900,500);reinterpret_cast<MINMAXINFO*>(b)->ptMinTrackSize=p;return 0;}
 case WM_DPICHANGED:ui::changeDpi(w,a,b);restyle();return 0;
 case WM_SETTINGCHANGE:if(!ui::settingsChanged(a,b))return 0;[[fallthrough]];case WM_THEMECHANGED:case WM_SYSCOLORCHANGE:ui::changeDpi(w,MAKELONG(ui::dpi,ui::dpi),0);if(app.list)restyle();return 0;
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:return ui::color(reinterpret_cast<HDC>(a),reinterpret_cast<HWND>(b));
 case WM_MEASUREITEM:reinterpret_cast<MEASUREITEMSTRUCT*>(b)->itemHeight=UINT(ui::d(31));return TRUE;
 case WM_DRAWITEM:{auto p=reinterpret_cast<DRAWITEMSTRUCT*>(b);if(p->CtlID==SummaryId){ui::buffered(p,drawSummary);return TRUE;}if(p->CtlID==StepsId){ui::buffered(p,drawSteps);return TRUE;}if(p->CtlID==CategoryId){ui::buffered(p,drawCategory);return TRUE;}if(ui::drawButton(b))return TRUE;break;}
 case WM_NOTIFY:{auto n=reinterpret_cast<NMHDR*>(b);if(n->idFrom!=ListId)break;
  if(n->code==NM_CUSTOMDRAW)return listDraw(reinterpret_cast<NMLVCUSTOMDRAW*>(b));
  if(n->code==LVN_ITEMCHANGING){auto c=reinterpret_cast<NMLISTVIEW*>(b);return !app.filling&&(c->uChanged&LVIF_STATE)&&((c->uOldState^c->uNewState)&LVIS_STATEIMAGEMASK)&&c->lParam>=0&&size_t(c->lParam)<apps.size()&&apps[size_t(c->lParam)].page;}
  if(n->code==LVN_ITEMCHANGED){auto c=reinterpret_cast<NMLISTVIEW*>(b);const UINT box=c->uNewState&LVIS_STATEIMAGEMASK;if(app.filling||!(c->uChanged&LVIF_STATE)||!box||box==(c->uOldState&LVIS_STATEIMAGEMASK))return 0;const int at=appAt(c->iItem);if(at<0||apps[size_t(at)].page)return 0;
   app.chosen.set(size_t(at),box==INDEXTOSTATEIMAGEMASK(2));ListView_RedrawItems(app.list,c->iItem,c->iItem);changed();return 0;}
  if(n->code==NM_CLICK||n->code==NM_DBLCLK){auto c=reinterpret_cast<NMITEMACTIVATE*>(b);LVHITTESTINFO h{};h.pt=c->ptAction;const int item=ListView_HitTest(app.list,&h);if(item>=0&&!(h.flags&LVHT_ONITEMSTATEICON&&!(h.flags&LVHT_ONITEMLABEL)&&!apps[size_t(std::max(0,appAt(item)))].page))toggle(item);return 0;}
  if(n->code==NM_SETFOCUS&&ListView_GetNextItem(app.list,-1,LVNI_FOCUSED)<0&&ListView_GetItemCount(app.list))ListView_SetItemState(app.list,0,LVIS_FOCUSED,LVIS_FOCUSED); // Tab shows where the keyboard is
  if(n->code==LVN_KEYDOWN){auto k=reinterpret_cast<NMLVKEYDOWN*>(b);const int item=ListView_GetNextItem(app.list,-1,LVNI_FOCUSED);if(k->wVKey==VK_SPACE&&item>=0){const int at=appAt(item);if(at>=0&&apps[size_t(at)].page){openPage(size_t(at));return TRUE;}}return 0;}
  break;}
 case WM_COMMAND:{const int id=LOWORD(a),code=HIWORD(a);
  if(id==SearchId&&code==EN_CHANGE){if(GetWindowTextLengthW(app.search))SendMessageW(app.categories,LB_SETCURSEL,0,0);fill();return 0;}
  if(id==CategoryId&&code==LBN_SELCHANGE){if(GetWindowTextLengthW(app.search)){const auto at=SendMessageW(app.categories,LB_GETCURSEL,0,0);SetWindowTextW(app.search,L"");SendMessageW(app.categories,LB_SETCURSEL,WPARAM(at),0);}fill();return 0;}
  if(code!=BN_CLICKED)break;
  if(id>=QuickId&&id<QuickId+int(app.quick.size())){const auto& s=quickPicks()[size_t(id-QuickId)];Selection more;for(auto i:s.ids)if(const int at=indexOf(i);at>=0)more.set(size_t(at));add(more,s.name);return 0;}
  switch(id){case CopyId:copyCommands();return 0;case ShowId:app.copied=false;sync();SetFocus(app.copy);return 0;case HelpId:wingetHelp();return 0;case SaveId:saveSet();return 0;
   case OpenId:{std::wstring path;if(pick(false,path))openSet(path);return 0;}
   case ClearId:SetFocus(app.list);app.chosen.reset();showChecks();InvalidateRect(app.list,nullptr,FALSE);changed();return 0;}break;}
 case WM_DESTROY:if(app.worker.joinable())app.worker.join();if(app.logos)DeleteObject(app.logos);app.logos=nullptr;ui::cleanup();PostQuitMessage(0);return 0;}
 return DefWindowProcW(w,m,a,b);}
}
#ifndef FIXMERE_APPS_TEST
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show){ui::awareness();if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&controls);
 WNDCLASSW c{};c.hInstance=instance;c.lpfnWndProc=proc;c.lpszClassName=L"Fixmere.Fixmere Apps";c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));RegisterClassW(&c);
 HWND w=CreateWindowExW(0,c.lpszClassName,L"Fixmere - Apps",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1180,820,nullptr,nullptr,instance,nullptr);if(!w)return 1;ui::initialSize(w,1180,820);ShowWindow(w,show);
 MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){if(!IsDialogMessageW(w,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}CoUninitialize();return int(msg.wParam);}
#endif
#include "../resources/build_version.hpp"
