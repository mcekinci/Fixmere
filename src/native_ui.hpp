#include "../resources/build_version.hpp"
#pragma once
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <shellapi.h>
#include <objbase.h>
#include <oleacc.h>
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <type_traits>
#include "native_layout.hpp"
#include "ui_tokens.hpp"
#include "progress_card.hpp"
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"uxtheme.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"oleaut32.lib")
#pragma comment(linker,"/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
namespace ui {
inline UINT dpi=96;
inline HFONT body=nullptr, title=nullptr, section=nullptr, captionFont=nullptr, strong=nullptr, glyphs=nullptr;
inline std::vector<std::pair<int,HFONT>> glyphFonts;
inline HBRUSH paper=nullptr, canvas=nullptr;
inline bool highContrast=false;
inline HWND brandControl=nullptr;inline int brandId=1; // the header logo and window icon; tools that share a program set their own with brand()
inline COLORREF ink=RGB(24,45,63), muted=RGB(71,89,105), accent=RGB(20,83,135), ground=RGB(242,246,249), white=RGB(255,255,255);
inline int d(int n){return MulDiv(n,(int)dpi,96);}
// Tint and rule tokens: soft fills and hairlines; High Contrast maps them to system colours.
inline COLORREF tokenColor(COLORREF normal,int system){return highContrast?GetSysColor(system):normal;}
inline COLORREF tintSoft(){return tokenColor(RGB(247,249,251),COLOR_WINDOW);}   // card and panel fill
inline COLORREF tintFill(){return tokenColor(RGB(234,239,244),COLOR_BTNFACE);}  // tracks, markers
inline COLORREF tintAccent(){return tokenColor(RGB(234,243,251),COLOR_BTNFACE);} // selected row, selected button
inline COLORREF hairline(){return tokenColor(RGB(221,227,233),COLOR_WINDOWTEXT);}    // card edge, divider
inline COLORREF rule(){return tokenColor(RGB(190,200,210),COLOR_WINDOWTEXT);}         // quiet line: a connector, a step not reached yet
inline COLORREF controlEdge(){return tokenColor(RGB(116,134,153),COLOR_WINDOWTEXT);}  // outline of a control that can be used: 3.7:1 on white, 3.4:1 on the ground
inline COLORREF ruleStrong(){return tokenColor(RGB(150,165,180),COLOR_WINDOWTEXT);}   // tree lines, quiet icons
inline void awareness(){using F=BOOL(WINAPI*)(HANDLE);auto f=(F)GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext");if(f)f((HANDLE)-4);else SetProcessDPIAware();}
inline UINT windowDpi(HWND w){using F=UINT(WINAPI*)(HWND);auto f=(F)GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetDpiForWindow");return f?f(w):96;}
inline bool variableFont(){static int has=-1;if(has<0){has=0;LOGFONTW lf{};lf.lfCharSet=DEFAULT_CHARSET;wcscpy_s(lf.lfFaceName,L"Segoe UI Variable Text");HDC dc=GetDC(nullptr);EnumFontFamiliesExW(dc,&lf,[](const LOGFONTW*,const TEXTMETRICW*,DWORD,LPARAM p)->int{*reinterpret_cast<int*>(p)=1;return 0;},reinterpret_cast<LPARAM>(&has),0);ReleaseDC(nullptr,dc);}return has==1;}
// Windows line-icon font (Segoe Fluent Icons on 11, Segoe MDL2 Assets on 10); none in WinPE, so callers fall back to text.
inline const wchar_t* glyphFace(){static int which=-1;if(which<0){which=0;HDC dc=GetDC(nullptr);for(int i:{1,2}){LOGFONTW lf{};lf.lfCharSet=DEFAULT_CHARSET;wcscpy_s(lf.lfFaceName,i==1?L"Segoe Fluent Icons":L"Segoe MDL2 Assets");int found=0;EnumFontFamiliesExW(dc,&lf,[](const LOGFONTW*,const TEXTMETRICW*,DWORD,LPARAM p)->int{*reinterpret_cast<int*>(p)=1;return 0;},reinterpret_cast<LPARAM>(&found),0);if(found){which=i;break;}}ReleaseDC(nullptr,dc);}return which==1?L"Segoe Fluent Icons":which==2?L"Segoe MDL2 Assets":nullptr;}
inline HFONT makeFont(int size,int weight,bool display=false){return CreateFontW(-d(size),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,!variableFont()?L"Segoe UI":display?L"Segoe UI Variable Display":L"Segoe UI Variable Text");}
// Smooth (anti-aliased) rounded shapes through the GDI+ flat API. It is loaded at run time, so a
// WinPE image without gdiplus.dll still starts and simply draws with plain GDI.
struct Gdip {bool tried=false,ok=false;
 int(WINAPI*Startup)(ULONG_PTR*,const void*,void*)=nullptr;int(WINAPI*FromHDC)(HDC,void**)=nullptr;int(WINAPI*DeleteGraphics)(void*)=nullptr;int(WINAPI*Smoothing)(void*,int)=nullptr;
 int(WINAPI*CreatePath)(int,void**)=nullptr;int(WINAPI*DeletePath)(void*)=nullptr;int(WINAPI*AddArc)(void*,float,float,float,float,float,float)=nullptr;int(WINAPI*ClosePath)(void*)=nullptr;
 int(WINAPI*SolidFill)(DWORD,void**)=nullptr;int(WINAPI*DeleteBrush)(void*)=nullptr;int(WINAPI*Pen)(DWORD,float,int,void**)=nullptr;int(WINAPI*DeletePen)(void*)=nullptr;int(WINAPI*FillPath)(void*,void*,void*)=nullptr;int(WINAPI*DrawPath)(void*,void*,void*)=nullptr;
 // Optional, for graph_line.hpp, which checks them before use. A point is two floats.
 int(WINAPI*DrawLines)(void*,void*,const void*,int)=nullptr;int(WINAPI*FillPolygon)(void*,void*,const void*,int,int)=nullptr;int(WINAPI*DashStyle)(void*,int)=nullptr;int(WINAPI*LineJoin)(void*,int)=nullptr;
 int(WINAPI*LineBrush)(const void*,const void*,DWORD,DWORD,int,void**)=nullptr;int(WINAPI*FillEllipse)(void*,void*,float,float,float,float)=nullptr;};
inline Gdip&gdip(){static Gdip g;if(g.tried)return g;g.tried=true;HMODULE m=LoadLibraryExW(L"gdiplus.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!m)return g;
 auto get=[m](auto&f,const char*name){f=reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m,name)));return f!=nullptr;};
 bool all=get(g.Startup,"GdiplusStartup")&&get(g.FromHDC,"GdipCreateFromHDC")&&get(g.DeleteGraphics,"GdipDeleteGraphics")&&get(g.Smoothing,"GdipSetSmoothingMode")&&get(g.CreatePath,"GdipCreatePath")&&get(g.DeletePath,"GdipDeletePath")&&get(g.AddArc,"GdipAddPathArc")&&get(g.ClosePath,"GdipClosePathFigure")&&get(g.SolidFill,"GdipCreateSolidFill")&&get(g.DeleteBrush,"GdipDeleteBrush")&&get(g.Pen,"GdipCreatePen1")&&get(g.DeletePen,"GdipDeletePen")&&get(g.FillPath,"GdipFillPath")&&get(g.DrawPath,"GdipDrawPath");
 if(all){get(g.DrawLines,"GdipDrawLines");get(g.FillPolygon,"GdipFillPolygon");get(g.DashStyle,"GdipSetPenDashStyle");get(g.LineJoin,"GdipSetPenLineJoin");get(g.LineBrush,"GdipCreateLineBrush");get(g.FillEllipse,"GdipFillEllipse");}
 struct Input{UINT32 version=1;void*callback=nullptr;BOOL noThread=FALSE,noCodecs=FALSE;}input;ULONG_PTR token=0;g.ok=all&&g.Startup(&token,&input,nullptr)==0;return g;}
inline DWORD argb(COLORREF c){return 0xff000000u|(DWORD(GetRValue(c))<<16)|(DWORD(GetGValue(c))<<8)|GetBValue(c);}
// edge==CLR_NONE draws no outline.
inline void roundRect(HDC dc,RECT r,int radius,COLORREF fill,COLORREF edge,float edgeWidth=1.f){
 auto&g=gdip();void*gr=nullptr;
 if(g.ok&&g.FromHDC(dc,&gr)==0){g.Smoothing(gr,4);void*path=nullptr;g.CreatePath(0,&path);float x=r.left+.5f,y=r.top+.5f,w=float(r.right-r.left)-1.f,h=float(r.bottom-r.top)-1.f,dd=std::min({2.f*radius,w,h});
  g.AddArc(path,x,y,dd,dd,180,90);g.AddArc(path,x+w-dd,y,dd,dd,270,90);g.AddArc(path,x+w-dd,y+h-dd,dd,dd,0,90);g.AddArc(path,x,y+h-dd,dd,dd,90,90);g.ClosePath(path);
  void*brush=nullptr;g.SolidFill(argb(fill),&brush);g.FillPath(gr,brush,path);g.DeleteBrush(brush);if(edge!=CLR_NONE){void*pen=nullptr;g.Pen(argb(edge),edgeWidth,2,&pen);g.DrawPath(gr,pen,path);g.DeletePen(pen);}
  g.DeletePath(path);g.DeleteGraphics(gr);return;}
 HBRUSH b=CreateSolidBrush(fill);HPEN pen=edge==CLR_NONE?(HPEN)GetStockObject(NULL_PEN):CreatePen(PS_SOLID,std::max(1,int(edgeWidth)),edge);auto oldPen=SelectObject(dc,pen);auto oldBrush=SelectObject(dc,b);RoundRect(dc,r.left,r.top,r.right,r.bottom,2*radius,2*radius);SelectObject(dc,oldBrush);SelectObject(dc,oldPen);if(edge!=CLR_NONE)DeleteObject(pen);DeleteObject(b);}
// Files dropped from a program without administrator rights (Explorer): Windows blocks them for an elevated window unless it asks for them.
inline void acceptDrops(HWND w){DragAcceptFiles(w,TRUE);for(UINT m:{UINT(WM_DROPFILES),UINT(WM_COPYDATA),UINT(0x0049)/* WM_COPYGLOBALDATA */})ChangeWindowMessageFilterEx(w,m,MSGFLT_ALLOW,nullptr);}
// Title bar in the window's own ground colour (Windows 11; ignored elsewhere and in WinPE).
inline void frame(HWND w){using F=HRESULT(WINAPI*)(HWND,DWORD,LPCVOID,DWORD);static HMODULE m=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);auto f=m?reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m,"DwmSetWindowAttribute"))):nullptr;if(!f)return;COLORREF caption=highContrast?0xffffffff:ground,label=highContrast?0xffffffff:ink;f(w,35,&caption,sizeof(caption));f(w,36,&label,sizeof(label));}
inline void cleanup(){for(auto& g:glyphFonts)DeleteObject(g.second);glyphFonts.clear();for(auto f:{body,title,section,captionFont,strong,glyphs})if(f)DeleteObject(f);body=title=section=captionFont=strong=glyphs=nullptr;if(paper)DeleteObject(paper);if(canvas)DeleteObject(canvas);paper=canvas=nullptr;}
inline HICON icon(int id,int size){return (HICON)LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(id),IMAGE_ICON,d(size),d(size),LR_SHARED);}
inline HWND symbol(HWND w,int resource,int id,int size=32){auto c=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_ICON|SS_REALSIZECONTROL,0,0,d(size),d(size),w,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);SendMessageW(c,STM_SETICON,(WPARAM)icon(resource,size),0);SetPropW(c,L"FixmereIconId",(HANDLE)(INT_PTR)resource);return c;}
inline void symbolSize(HWND c,int size);
inline void brand(HWND w,int id){brandId=id;SendMessageW(w,WM_SETICON,ICON_BIG,(LPARAM)icon(id,32));SendMessageW(w,WM_SETICON,ICON_SMALL,(LPARAM)icon(id,16));if(IsWindow(brandControl)){SetPropW(brandControl,L"FixmereIconId",(HANDLE)(INT_PTR)id);symbolSize(brandControl,40);}}
inline void symbolSize(HWND c,int size){auto id=(int)(INT_PTR)GetPropW(c,L"FixmereIconId");if(id)SendMessageW(c,STM_SETICON,(WPARAM)icon(id,size),0);}
inline int notify(HWND owner,const wchar_t*caption,const wchar_t*instruction,const wchar_t*content=L"",PCWSTR icon=TD_WARNING_ICON); // defined with the other dialog helpers below
inline LRESULT CALLBACK buildAboutProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
 if(m==WM_SYSCOMMAND&&(wp&0xfff0)==0x1fe0){wchar_t name[256]{};GetWindowTextW(w,name,256);notify(w,L"About Fixmere",name,L"Version " FIXMERE_VERSION_TEXT,TD_INFORMATION_ICON);return 0;}
 if(m==WM_NCDESTROY){RemovePropW(w,L"FixmereBuildInfo");RemoveWindowSubclass(w,buildAboutProc,91);}return DefSubclassProc(w,m,wp,lp);
}
inline void init(HWND w,UINT requestedDpi=0){if(!GetPropW(w,L"FixmereBuildInfo")){auto menu=GetSystemMenu(w,FALSE);if(menu){AppendMenuW(menu,MF_SEPARATOR,0,nullptr);AppendMenuW(menu,MF_STRING,0x1fe0,L"About Fixmere...");}SetWindowSubclass(w,buildAboutProc,91,0);SetPropW(w,L"FixmereBuildInfo",(HANDLE)1);}cleanup();dpi=requestedDpi?requestedDpi:windowDpi(w);ink=RGB(24,45,63);muted=RGB(71,89,105);accent=RGB(20,83,135);ground=RGB(242,246,249);white=RGB(255,255,255);HIGHCONTRASTW hc{sizeof(hc)};SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0);highContrast=(hc.dwFlags&HCF_HIGHCONTRASTON)!=0;
#ifdef FIXMERE_FORCE_HC
 highContrast=true; // preview captures only: draws every screen on the High Contrast path without touching the system theme
#endif
 if(highContrast){ink=GetSysColor(COLOR_WINDOWTEXT);muted=ink;accent=GetSysColor(COLOR_HIGHLIGHT);ground=white=GetSysColor(COLOR_WINDOW);}
 SendMessageW(w,WM_SETICON,ICON_BIG,(LPARAM)icon(brandId,32));SendMessageW(w,WM_SETICON,ICON_SMALL,(LPARAM)icon(brandId,16));
 if(!IsWindow(brandControl))brandControl=symbol(w,brandId,9000,40);else symbolSize(brandControl,40);
 frame(w);body=makeFont(14,FW_NORMAL);title=makeFont(24,FW_SEMIBOLD,true);section=makeFont(16,FW_SEMIBOLD);captionFont=makeFont(12,FW_NORMAL);strong=makeFont(13,FW_SEMIBOLD);glyphs=glyphFace()?CreateFontW(-d(16),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,glyphFace()):nullptr;paper=CreateSolidBrush(white);canvas=CreateSolidBrush(ground);
}
inline LRESULT CALLBACK listProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
inline void reportListColors(HWND list){ListView_SetBkColor(list,white);ListView_SetTextBkColor(list,white);ListView_SetTextColor(list,ink);}
inline void changeDpi(HWND w,WPARAM value,LPARAM bounds){
 init(w,HIWORD(value));
 EnumChildWindows(w,[](HWND c,LPARAM)->BOOL{const auto role=(INT_PTR)GetPropW(c,L"FixmereFont");SendMessageW(c,WM_SETFONT,(WPARAM)(role==1?title:role==2?section:role==3?captionFont:role==4?strong:body),TRUE);DWORD_PTR data=0;if(GetWindowSubclass(c,listProc,8,&data))reportListColors(c);return TRUE;},0);
 if(bounds){auto r=reinterpret_cast<RECT*>(bounds);SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);}
}
// A report list takes its row height from its image list; call it again after changeDpi so rows follow the screen's scale.
inline void rowHeight(HIMAGELIST& rows,std::initializer_list<HWND> lists,int height){
 const auto next=ImageList_Create(1,d(height),ILC_COLOR32,1,0);if(!next)return;
 for(HWND list:lists)ListView_SetImageList(list,next,LVSIL_SMALL);
 if(rows)ImageList_Destroy(rows);
 rows=next;
}
inline HWND text(HWND w,const wchar_t* value,int id,HFONT font=nullptr,DWORD extra=0){HWND c=CreateWindowExW(0,L"STATIC",value,WS_CHILD|WS_VISIBLE|SS_NOPREFIX|extra,0,0,1,1,w,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,(WPARAM)(font?font:body),FALSE);if(font)SetPropW(c,L"FixmereFont",(HANDLE)(INT_PTR)(font==title?1:font==section?2:font==captionFont?3:font==strong?4:0));return c;}
inline void glideEnd(HWND=nullptr);
// PROPID_ACC_ROLE, _STATE, _DESCRIPTION and _NAME of oleacc.h, which no import library holds.
inline constexpr GUID accRole{0xcb905ff2,0x7bd1,0x4c05,{0xb3,0xc8,0xe6,0xc2,0x41,0x36,0x4d,0x70}},accState{0xa8d4d5b0,0x0a21,0x42d0,{0xa5,0xc0,0x51,0x4e,0x98,0x4f,0x45,0x7b}},accDescription{0x4d48dfe4,0xbd3f,0x491f,{0xa6,0x48,0x49,0x2d,0x6f,0x20,0xc5,0x88}},accName{0x608d3df8,0x8128,0x4aa7,{0xa4,0x28,0xf5,0x5e,0x49,0x26,0x72,0x91}};
inline IAccPropServices* accProps(){static IAccPropServices* const p=[]{IAccPropServices* made=nullptr;const auto make=[&]{return CoCreateInstance(__uuidof(CAccPropServices),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&made));};
  if(make()==CO_E_NOTINITIALIZED&&SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE)))make();return made;}();return p;}
inline LRESULT CALLBACK namedProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR){
 if(m==WM_SETTEXT&&RemovePropW(w,L"FixmereSpoken"))if(auto p=accProps())p->ClearHwndProps(w,DWORD(OBJID_CLIENT),CHILDID_SELF,&accName,1); /* a new text replaces what announce() said */
 if(m==WM_NCDESTROY){RemovePropW(w,L"FixmereSpoken");if(auto p=accProps())p->ClearHwndProps(w,DWORD(OBJID_CLIENT),CHILDID_SELF,&accName,1);RemoveWindowSubclass(w,namedProc,id);}return DefSubclassProc(w,m,a,b);}
// The name screen readers say for a list or field. Without one, Windows takes the text of whatever control comes before it.
inline void named(HWND w,const wchar_t* name){if(auto p=accProps())if(SUCCEEDED(p->SetHwndPropStr(w,DWORD(OBJID_CLIENT),CHILDID_SELF,accName,name)))SetWindowSubclass(w,namedProc,32,0);}
inline void radioState(HWND w){VARIANT v{};v.vt=VT_I4;v.lVal=STATE_SYSTEM_FOCUSABLE|(GetPropW(w,L"FixmereSelected")?STATE_SYSTEM_CHECKED:0)|(GetFocus()==w?STATE_SYSTEM_FOCUSED:0)|(IsWindowEnabled(w)?0:STATE_SYSTEM_UNAVAILABLE);
 if(auto p=accProps())if(SUCCEEDED(p->SetHwndProp(w,DWORD(OBJID_CLIENT),CHILDID_SELF,accState,v)))NotifyWinEvent(EVENT_OBJECT_STATECHANGE,w,OBJID_CLIENT,CHILDID_SELF);}
// Says text to screen readers when work ends or fails, without moving the focus: the control becomes a polite live region.
inline void announce(HWND w,const wchar_t* text){static const GUID live{0xc12bcd8e,0x2a8e,0x4950,{0x8a,0xe7,0x36,0x25,0x11,0x1d,0x58,0xeb}}; /* LiveSetting_Property_GUID */
 named(w,text);SetPropW(w,L"FixmereSpoken",HANDLE(1));if(auto p=accProps()){VARIANT v{};v.vt=VT_I4;v.lVal=1;p->SetHwndProp(w,DWORD(OBJID_CLIENT),CHILDID_SELF,live,v);NotifyWinEvent(0x8019 /* EVENT_OBJECT_LIVEREGIONCHANGED */,w,OBJID_CLIENT,CHILDID_SELF);}}
// Says the control's own text.
inline void announce(HWND w){wchar_t text[512]{};GetWindowTextW(w,text,512);announce(w,text);}
// Windows takes the focus away from a control that is disabled and gives it to nobody: Tab, Enter and F5 are dead then.
// Call with the disabled control; the focus goes to the next one that works, after the caller has enabled the others (Stop).
inline constexpr UINT RefocusMessage=WM_APP+0x3F1;
/* the window itself has the focus when somebody came back from another program while every control was off */
inline bool lostFocus(HWND w){const HWND root=GetAncestor(w,GA_ROOT),focus=GetFocus();return (!focus||focus==root)&&GetActiveWindow()==root;}
inline void refocus(HWND w){if(!lostFocus(w))return;const HWND root=GetAncestor(w,GA_ROOT),next=GetNextDlgTabItem(root,w,FALSE);if(next&&IsWindowEnabled(next)&&IsWindowVisible(next))SetFocus(next);}
inline LRESULT CALLBACK buttonProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){if(msg==WM_ERASEBKGND)return 1;if(msg==WM_MOUSEMOVE){if(!GetPropW(w,L"FixmereHover")){SetPropW(w,L"FixmereHover",(HANDLE)1);TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,w,0};TrackMouseEvent(&t);InvalidateRect(w,nullptr,FALSE);}}if(msg==WM_MOUSELEAVE){RemovePropW(w,L"FixmereHover");InvalidateRect(w,nullptr,FALSE);}
 /* Enter presses the focused button: an owner-drawn button cannot be a dialog's default button, so Windows does not do it */
 if(msg==WM_GETDLGCODE&&lp&&wp==VK_RETURN)return DefSubclassProc(w,msg,wp,lp)|DLGC_WANTMESSAGE;if(msg==WM_KEYDOWN&&wp==VK_RETURN){if(!(lp&(1<<30)))PostMessageW(w,BM_CLICK,0,0);return 0;}
 if(msg==WM_ENABLE){if(!wp&&!GetFocus()&&lostFocus(w))PostMessageW(w,RefocusMessage,0,0);if(GetPropW(w,L"FixmereChoice"))radioState(w);}
 if(msg==RefocusMessage){refocus(w);return 0;}
 if((msg==WM_SETFOCUS||msg==WM_KILLFOCUS)&&GetPropW(w,L"FixmereChoice")){const auto done=DefSubclassProc(w,msg,wp,lp);radioState(w);return done;}
 if(msg==WM_NCDESTROY){glideEnd(w);if(RemovePropW(w,L"FixmereChoice"))if(auto p=accProps())p->ClearHwndProps(w,DWORD(OBJID_CLIENT),CHILDID_SELF,&accState,1);RemovePropW(w,L"FixmereHover");RemovePropW(w,L"FixmerePrimary");RemovePropW(w,L"FixmereDanger");RemovePropW(w,L"FixmereSelected");RemovePropW(w,L"FixmereGlides");RemovePropW(w,L"FixmereGlyph");RemovePropW(w,L"FixmereGlyphColor");RemovePropW(w,L"FixmereGlyphOutline");RemovePropW(w,L"FixmereNav");for(auto p:{L"FixmereGlyphOnly",L"FixmereTile",L"FixmereTileIcon",L"FixmereTileText",L"FixmereTileState",L"FixmereTileLevel",L"FixmereTileFlat",L"FixmereTileRow",L"FixmereTileBadge",L"FixmereLink",L"FixmereLargeTileIcons"})RemovePropW(w,p);RemoveWindowSubclass(w,buttonProc,1);}return DefSubclassProc(w,msg,wp,lp);}
inline HWND button(HWND w,const wchar_t* value,int id,bool primary=false){HWND c=CreateWindowExW(0,L"BUTTON",value,WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW|BS_NOTIFY,0,0,1,1,w,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);SendMessageW(c,WM_SETFONT,(WPARAM)body,FALSE);if(primary)SetPropW(c,L"FixmerePrimary",(HANDLE)1);SetWindowSubclass(c,buttonProc,1,0);return c;}
// Surface windows: a light ground with white rounded cards (rects registered by the layout code)
// and flat text fields whose rounded frame is painted by the parent.
inline std::vector<std::pair<HWND,RECT>>&cardList(){static std::vector<std::pair<HWND,RECT>> v;return v;}
inline std::vector<std::pair<HWND,RECT>>&fieldList(){static std::vector<std::pair<HWND,RECT>> v;return v;}
// Windows fills a newly exposed strip (resize, maximise) with the class brush until WM_PAINT runs: make it the ground, never black (no brush) or white.
inline void surface(HWND w){SetPropW(w,L"FixmereSurface",(HANDLE)1);static COLORREF colour=CLR_INVALID;static HBRUSH brush=nullptr;if(colour!=ground){colour=ground;brush=CreateSolidBrush(ground);}SetClassLongPtrW(w,GCLP_HBRBACKGROUND,(LONG_PTR)brush);} // shortcut: an old brush is kept (classes may still point at it) when ground changes, e.g. High Contrast
inline void clearCards(HWND w){auto&v=cardList();v.erase(std::remove_if(v.begin(),v.end(),[w](const std::pair<HWND,RECT>&c){return c.first==w;}),v.end());}
inline void card(HWND w,int x,int y,int width,int height){cardList().push_back({w,RECT{d(x),d(y),d(x+width),d(y+height)}});}
// The action bar: a white band from y (DIP) to the window's bottom edge with a hairline on top, holding a tool's main buttons as Fixmere Disk's footer does. A negative y removes it.
inline std::vector<std::pair<HWND,int>>& barList(){static std::vector<std::pair<HWND,int>> v;return v;}
inline void actionBar(HWND w,int y){auto&v=barList();v.erase(std::remove_if(v.begin(),v.end(),[w](const std::pair<HWND,int>&b){return b.first==w;}),v.end());if(y>=0)v.push_back({w,d(y)});}
inline bool onCard(HWND c){HWND parent=GetParent(c);RECT r{};GetWindowRect(c,&r);MapWindowPoints(nullptr,parent,reinterpret_cast<POINT*>(&r),2);POINT mid{(r.left+r.right)/2,(r.top+r.bottom)/2};for(auto&entry:cardList())if(entry.first==parent&&PtInRect(&entry.second,mid))return true;for(auto&bar:barList())if(bar.first==parent&&mid.y>=bar.second)return true;return false;}
inline COLORREF surfaceBack(HWND c){HWND parent=GetParent(c);if(highContrast)return GetSysColor(COLOR_WINDOW);if(GetPropW(parent,L"FixmereSurface"))return onCard(c)?white:ground;return GetPropW(parent,L"FixmereCanvas")?ground:white;}
inline LRESULT CALLBACK fieldProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){if(m==WM_SETFOCUS||m==WM_KILLFOCUS||m==WM_ENABLE){for(auto&f:fieldList())if(f.first==w){RECT r=f.second;InflateRect(&r,d(2),d(2));InvalidateRect(GetParent(w),&r,FALSE);}}if(m==WM_NCDESTROY){auto&v=fieldList();v.erase(std::remove_if(v.begin(),v.end(),[w](const std::pair<HWND,RECT>&f){return f.first==w;}),v.end());RemovePropW(w,L"FixmereField");RemoveWindowSubclass(w,fieldProc,7);}return DefSubclassProc(w,m,wp,lp);}
// The edit sits inside its painted frame: a press or drag that starts in the padding goes to the edit, and the pointer is a text cursor there too.
inline LRESULT CALLBACK fieldParentProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR){
 if(m==WM_LBUTTONDOWN||(m==WM_SETCURSOR&&HWND(wp)==w&&LOWORD(lp)==HTCLIENT)){POINT p{static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp))};if(m==WM_SETCURSOR){GetCursorPos(&p);ScreenToClient(w,&p);}
  for(auto&f:fieldList())if(GetParent(f.first)==w&&PtInRect(&f.second,p)&&IsWindowVisible(f.first)&&IsWindowEnabled(f.first)){
   if(m==WM_SETCURSOR){SetCursor(LoadCursorW(nullptr,MAKEINTRESOURCEW(32513))/* IDC_IBEAM; some tools build without UNICODE */);return TRUE;}
   const HWND edit=f.first;RECT r{};GetClientRect(edit,&r);MapWindowPoints(w,edit,&p,1);p={std::clamp<LONG>(p.x,0,std::max<LONG>(r.right-1,0)),std::clamp<LONG>(p.y,0,std::max<LONG>(r.bottom-1,0))};
   SendMessageW(edit,m,wp,MAKELPARAM(p.x,p.y));return 0;}}
 if(m==WM_NCDESTROY)RemoveWindowSubclass(w,fieldParentProc,id);
 return DefSubclassProc(w,m,wp,lp);}
// A single-line edit without the sunken 3D border; ui::place() then treats its rect as the frame.
inline void field(HWND c){SetWindowLongPtrW(c,GWL_EXSTYLE,GetWindowLongPtrW(c,GWL_EXSTYLE)&~WS_EX_CLIENTEDGE);SetWindowLongPtrW(c,GWL_STYLE,GetWindowLongPtrW(c,GWL_STYLE)&~WS_BORDER);SetWindowPos(c,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);SetPropW(c,L"FixmereField",(HANDLE)1);SetWindowSubclass(c,fieldProc,7,0);SetWindowSubclass(GetParent(c),fieldParentProc,13,0);}
inline void plain(HWND c){SetWindowLongPtrW(c,GWL_EXSTYLE,GetWindowLongPtrW(c,GWL_EXSTYLE)&~WS_EX_CLIENTEDGE);SetWindowPos(c,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);}
// Outline of a text field: accent while focused, the control edge when enabled, the hairline when disabled (system colours in High Contrast).
inline COLORREF fieldEdge(bool focus,bool on){return focus?accent:on?controlEdge():hairline();}
inline HWND glideParent();inline void drawGlide(HDC);
inline bool paintSurface(HWND w,UINT m,LRESULT&result){
 if(!GetPropW(w,L"FixmereSurface")||(m!=WM_PAINT&&m!=WM_ERASEBKGND))return false;result=1;if(m==WM_ERASEBKGND)return true;
 PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT c{};GetClientRect(w,&c);HDC mem=CreateCompatibleDC(dc);HBITMAP bitmap=CreateCompatibleBitmap(dc,std::max<LONG>(c.right,1),std::max<LONG>(c.bottom,1));auto oldBitmap=SelectObject(mem,bitmap);
 HBRUSH g=CreateSolidBrush(highContrast?GetSysColor(COLOR_WINDOW):ground);FillRect(mem,&c,g);DeleteObject(g);
 for(auto&entry:cardList())if(entry.first==w)roundRect(mem,entry.second,d(8),white,hairline());
 for(auto&bar:barList())if(bar.first==w&&!highContrast){RECT band{0,bar.second,c.right,c.bottom};FillRect(mem,&band,paper);RECT rule{0,bar.second,c.right,bar.second+1};HBRUSH line=CreateSolidBrush(hairline());FillRect(mem,&rule,line);DeleteObject(line);}
 for(auto&f:fieldList())if(GetParent(f.first)==w&&IsWindowVisible(f.first)){bool focus=GetFocus()==f.first,on=IsWindowEnabled(f.first)!=FALSE;roundRect(mem,f.second,d(5),white,fieldEdge(focus,on),focus?float(d(2)):1.f);}
 if(glideParent()==w)drawGlide(mem); // a repaint during a glide keeps the pill in the gaps between the buttons
 BitBlt(dc,0,0,c.right,c.bottom,mem,0,0,SRCCOPY);SelectObject(mem,oldBitmap);DeleteObject(bitmap);DeleteDC(mem);EndPaint(w,&ps);result=0;return true;}
// Fill of a choice card, the same feedback as a selected button; the outline says which one is chosen.
inline COLORREF choiceFill(bool chosen,const DRAWITEMSTRUCT* q){if(highContrast)return GetSysColor(chosen?COLOR_BTNFACE:COLOR_WINDOW);if(q->itemState&ODS_DISABLED)return chosen?tintAccent():white;
 return q->itemState&ODS_SELECTED?RGB(214,230,245):GetPropW(q->hwndItem,L"FixmereHover")?RGB(222,236,249):chosen?tintAccent():white;}
// Status tones: 0 information, 1 success, 2 warning, 3 error. tint is the soft fill, strongColor the icon and accent.
inline void tone(int level,COLORREF&tint,COLORREF&strongColor){progress_card::tone(highContrast,level,tint,strongColor);}
inline wchar_t toneGlyph(int level){static const wchar_t g[]={0xE946,0xE73E,0xE7BA,0xE783};return g[std::clamp(level,0,3)];}
// One icon-font glyph at any size; without the font (WinPE) a small dot stands in.
inline void glyph(HDC dc,RECT r,wchar_t g,COLORREF c,int size){if(auto face=glyphFace()){HFONT f=nullptr;const int px=d(size); /* by pixels: two windows can have different scales */for(auto& e:glyphFonts)if(e.first==px)f=e.second;if(!f){f=CreateFontW(-px,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face);glyphFonts.push_back({px,f});}auto old=SelectObject(dc,f);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);DrawTextW(dc,&g,1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);SelectObject(dc,old);return;}
 int s=d(std::max(4,size/2)),cx=(r.left+r.right)/2,cy=(r.top+r.bottom)/2;roundRect(dc,RECT{cx-s/2,cy-s/2,cx+s/2,cy+s/2},s/2,c,CLR_NONE);}
// A pill label at the right or left of r; with fitWidth, an empty rect means the label did not fit.
inline RECT chip(HDC dc,RECT r,const std::wstring&label,int level,bool left=false,bool fitWidth=false){auto old=SelectObject(dc,captionFont);SIZE s{};GetTextExtentPoint32W(dc,label.c_str(),int(label.size()),&s);int h=d(22),w=s.cx+d(22),top=(r.top+r.bottom-h)/2;
 if(fitWidth&&w>r.right-r.left){SelectObject(dc,old);return {};}
 const bool cut=w>r.right-r.left;if(cut)w=std::max<int>(0,r.right-r.left); // a long label ends in dots inside its row, never over the text beside it
 COLORREF tint,strongColor;tone(level,tint,strongColor);RECT p=left?RECT{r.left,top,r.left+w,top+h}:RECT{r.right-w,top,r.right,top+h};
 roundRect(dc,p,h/2,tint,highContrast?strongColor:CLR_NONE);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,strongColor);RECT words=p;if(cut)InflateRect(&words,-d(11),0);DrawTextW(dc,label.c_str(),-1,&words,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|(cut?DT_END_ELLIPSIS:0));SelectObject(dc,old);return p;}
// The status banner: a soft tinted strip with an accent bar, the tone's icon and one headline. With a headline height,
// the headline stays in that top band and the caller puts body text in the rest of the strip.
inline void banner(HDC dc,RECT r,int level,const std::wstring&headline,COLORREF back,int headlineHeight=0,bool wrap=false){COLORREF tint,strongColor;tone(level,tint,strongColor);HBRUSH b=CreateSolidBrush(back);FillRect(dc,&r,b);DeleteObject(b);roundRect(dc,r,d(8),tint,highContrast?strongColor:CLR_NONE);
 roundRect(dc,RECT{r.left+d(8),r.top+d(9),r.left+d(11),r.bottom-d(9)},d(2),strongColor,CLR_NONE);const LONG band=headlineHeight>0?std::min<LONG>(r.bottom,r.top+headlineHeight):r.bottom;glyph(dc,RECT{r.left+d(18),r.top,r.left+d(42),band},toneGlyph(level),strongColor,16);
 RECT text{r.left+d(50),r.top,r.right-d(12),band};auto old=SelectObject(dc,strong);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,ink);if(wrap){
  RECT measured=text;
  DrawTextW(dc,headline.c_str(),-1,&measured,DT_CALCRECT|DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX);
  text.top+=std::max<LONG>(0,(text.bottom-measured.bottom)/2);
  DrawTextW(dc,headline.c_str(),-1,&text,DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX);
 }else DrawTextW(dc,headline.c_str(),-1,&text,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);}
inline bool elevated(){HANDLE t{};TOKEN_ELEVATION e{};DWORD n=0;bool yes=OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&t)&&GetTokenInformation(t,TokenElevation,&e,sizeof(e),&n)&&e.TokenIsElevated;if(t)CloseHandle(t);return yes;}
inline bool shellStart(SHELLEXECUTEINFOW& start){return ShellExecuteExW(&start)!=FALSE;}
inline bool (*shellRun)(SHELLEXECUTEINFOW&)=shellStart; // tests replace it
// Windows' own Explorer by its full path; empty where there is none (Windows PE).
inline std::wstring explorerPath(){wchar_t folder[MAX_PATH]{};const UINT n=GetSystemWindowsDirectoryW(folder,MAX_PATH);if(!n||n>=MAX_PATH)return {};
 auto path=std::wstring(folder)+L"\\explorer.exe";return GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES?std::wstring():path;}
inline bool explorer(HWND w,const std::wstring& arguments){const auto path=explorerPath();if(path.empty())return false;SHELLEXECUTEINFOW s{sizeof(s)};s.hwnd=w;s.fMask=SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;s.lpFile=path.c_str();s.lpParameters=arguments.c_str();s.nShow=SW_SHOWNORMAL;return shellRun(s);}
// Opens a web page, document or folder. As administrator it goes through Explorer, so the browser or Excel runs as the signed-in user.
inline bool openOutside(HWND w,const std::wstring& target,bool admin=elevated()){if(target.empty()||target.find(L'"')!=std::wstring::npos)return false;
 if(admin&&!explorerPath().empty())return explorer(w,L"\""+target+L"\"");
 SHELLEXECUTEINFOW s{sizeof(s)};s.hwnd=w;s.fMask=SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;s.lpVerb=L"open";s.lpFile=target.c_str();s.nShow=SW_SHOWNORMAL;return shellRun(s);}
// Shows a file selected in its folder.
inline bool showInFolder(HWND w,const std::wstring& file){return explorer(w,L"/select,\""+file+L"\"");}
// Starts this program again through the normal Windows UAC prompt; true when the new copy started.
inline bool restartElevated(){wchar_t path[32768]{};if(!GetModuleFileNameW(nullptr,path,32768))return false;SHELLEXECUTEINFOW s{sizeof(s)};s.lpVerb=L"runas";s.lpFile=path;s.nShow=SW_SHOWNORMAL;return ShellExecuteExW(&s)!=FALSE;}
// A launcher tile: the whole card is one button with its icon, name, two-line description, state pill and arrow.
inline void tile(HWND button,HICON icon,const wchar_t*about){SetPropW(button,L"FixmereTile",(HANDLE)1);SetPropW(button,L"FixmereTileIcon",icon);SetPropW(button,L"FixmereTileText",(HANDLE)about);}
inline void tileState(HWND button,const wchar_t*state,int level){SetPropW(button,L"FixmereTileState",(HANDLE)state);SetPropW(button,L"FixmereTileLevel",(HANDLE)(INT_PTR)level);InvalidateRect(button,nullptr,FALSE);
 wchar_t caption[128]{};GetWindowTextW(button,caption,128);named(button,state&&*state?(std::wstring(caption)+L". "+state).c_str():caption);}
inline void drawTile(DRAWITEMSTRUCT*p,bool hot,bool pressed,bool disabled){RECT r=p->rcItem;
 // FixmereTileFlat: the open area of a card the parent paints (1; 2 adds a hairline under it, above the card's links). FixmereTileRow: a 56 DIP row.
 const auto flat=highContrast?0:(INT_PTR)GetPropW(p->hwndItem,L"FixmereTileFlat");const bool row=GetPropW(p->hwndItem,L"FixmereTileRow")!=nullptr;
 HBRUSH b=CreateSolidBrush(highContrast?GetSysColor(COLOR_WINDOW):flat?white:ground);FillRect(p->hDC,&r,b);DeleteObject(b);const bool focus=(p->itemState&ODS_FOCUS)&&!(p->itemState&ODS_NOFOCUSRECT),lit=!disabled&&(hot||focus);
 if(flat){if(lit||pressed)roundRect(p->hDC,r,d(7),pressed?RGB(239,244,250):RGB(247,250,253),CLR_NONE);if(flat==2){RECT rule{r.left+d(13),r.bottom-1,r.right-d(13),r.bottom};HBRUSH line=CreateSolidBrush(hairline());FillRect(p->hDC,&rule,line);DeleteObject(line);}}
 else roundRect(p->hDC,r,d(10),highContrast?white:pressed?RGB(239,244,250):lit?RGB(251,253,255):white,highContrast?GetSysColor(COLOR_WINDOWTEXT):lit?RGB(140,172,204):RGB(221,227,233),lit?1.6f:1.f);
 if(lit&&!highContrast)roundRect(p->hDC,row?RECT{r.left+d(1),r.top+d(14),r.left+d(4),r.bottom-d(14)}:RECT{r.left+d(1),r.top+d(14),r.left+d(4),r.top+d(58)},d(2),accent,CLR_NONE);
 if(row){const int size=GetPropW(p->hwndItem,L"FixmereLargeTileIcons")?32:24;SetBkMode(p->hDC,TRANSPARENT);
  if(auto icon=(HICON)GetPropW(p->hwndItem,L"FixmereTileIcon"))DrawIconEx(p->hDC,r.left+d(16),(r.top+r.bottom-d(size))/2,icon,d(size),d(size),0,nullptr,DI_NORMAL);
  int right=r.right-d(38);if(auto state=(const wchar_t*)GetPropW(p->hwndItem,L"FixmereTileState"))if(*state)right=chip(p->hDC,RECT{r.left,r.top,right,r.bottom},state,(int)(INT_PTR)GetPropW(p->hwndItem,L"FixmereTileLevel")).left-d(8);
  if(!disabled)glyph(p->hDC,RECT{r.right-d(34),r.top,r.right-d(12),r.bottom},0xE72A,highContrast?ink:lit?accent:RGB(150,165,180),12);
  wchar_t caption[128]{};GetWindowTextW(p->hwndItem,caption,128);const auto about=(const wchar_t*)GetPropW(p->hwndItem,L"FixmereTileText");
  auto old=SelectObject(p->hDC,captionFont);TEXTMETRICW line{};GetTextMetricsW(p->hDC,&line);RECT measure{r.left+d(size+28),0,right,0};if(about)DrawTextW(p->hDC,about,-1,&measure,DT_CALCRECT|DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX);
  const int lines=about?std::clamp(int((measure.bottom+line.tmHeight-1)/std::max(1L,line.tmHeight)),1,2):0,nameHeight=d(20),block=nameHeight+(about?2:0)*line.tmHeight,top=int(r.top)+std::max(d(4),(int(r.bottom-r.top)-block)/2);
  RECT n{r.left+d(size+28),top,right,top+nameHeight};SelectObject(p->hDC,strong);SetTextColor(p->hDC,disabled?muted:ink);DrawTextW(p->hDC,caption,-1,&n,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
  // FixmereTileBadge: a small chip after the name (Home's "New"); it is left out when it does not fit.
  if(auto badge=disabled?nullptr:(const wchar_t*)GetPropW(p->hwndItem,L"FixmereTileBadge")){SIZE s{};GetTextExtentPoint32W(p->hDC,caption,int(wcslen(caption)),&s);chip(p->hDC,RECT{n.left+s.cx+d(8),n.top,right,n.bottom},badge,0,true,true);}
  if(about){RECT a{n.left,n.bottom,right,n.bottom+lines*line.tmHeight};SelectObject(p->hDC,captionFont);SetTextColor(p->hDC,muted);DrawTextW(p->hDC,about,-1,&a,DT_LEFT|DT_TOP|DT_WORDBREAK|DT_EDITCONTROL|DT_END_ELLIPSIS|DT_NOPREFIX);}
  SelectObject(p->hDC,old);if(focus){RECT f=r;InflateRect(&f,-d(3),-d(3));DrawFocusRect(p->hDC,&f);}return;}
 const int iconSize=GetPropW(p->hwndItem,L"FixmereLargeTileIcons")?48:40;
 if(auto icon=(HICON)GetPropW(p->hwndItem,L"FixmereTileIcon"))DrawIconEx(p->hDC,r.left+d(18),r.top+d(18),icon,d(iconSize),d(iconSize),0,nullptr,DI_NORMAL);
 SetBkMode(p->hDC,TRANSPARENT);wchar_t caption[128]{};GetWindowTextW(p->hwndItem,caption,128);RECT t{r.left+d(iconSize+34),r.top+d(14),r.right-d(16),r.top+d(40)};auto old=SelectObject(p->hDC,section);SetTextColor(p->hDC,disabled?muted:ink);DrawTextW(p->hDC,caption,-1,&t,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
 if(auto about=(const wchar_t*)GetPropW(p->hwndItem,L"FixmereTileText")){RECT a{t.left,t.bottom,t.right,r.bottom-d(36)};SelectObject(p->hDC,captionFont);SetTextColor(p->hDC,muted);DrawTextW(p->hDC,about,-1,&a,DT_LEFT|DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX|DT_EDITCONTROL);}
 SelectObject(p->hDC,old);RECT foot{t.left,r.bottom-d(34),r.right-d(16),r.bottom-d(10)};
 if(auto state=(const wchar_t*)GetPropW(p->hwndItem,L"FixmereTileState"))if(*state)chip(p->hDC,foot,state,(int)(INT_PTR)GetPropW(p->hwndItem,L"FixmereTileLevel"),true);
 if(!disabled)glyph(p->hDC,RECT{foot.right-d(24),foot.top,foot.right,foot.bottom},0xE72A,highContrast?ink:lit?accent:RGB(150,165,180),14);
 if(focus){RECT f=r;InflateRect(&f,-d(4),-d(4));DrawFocusRect(p->hDC,&f);}}
// Owner-drawn statics paint into a memory bitmap that is copied in one step: no half-drawn frames, no flicker.
template<class Draw> inline void buffered(DRAWITEMSTRUCT*p,Draw draw){const RECT out=p->rcItem;const int w=std::max<int>(1,out.right-out.left),h=std::max<int>(1,out.bottom-out.top);HDC mem=CreateCompatibleDC(p->hDC);HBITMAP bitmap=CreateCompatibleBitmap(p->hDC,w,h);auto old=SelectObject(mem,bitmap);
 DRAWITEMSTRUCT copy=*p;copy.hDC=mem;copy.rcItem={0,0,w,h};draw(&copy);BitBlt(p->hDC,out.left,out.top,w,h,mem,0,0,SRCCOPY);SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);}
// ---- Motion: the chosen tab's pill glides, switches slide with a slight stretch ----
// Off when Windows' animations are off, in high contrast and in Windows PE.
inline bool glideOn();
inline bool motionOn(){static const bool pe=[]{HKEY k{};const bool yes=RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\MiniNT",0,KEY_READ,&k)==ERROR_SUCCESS;if(k)RegCloseKey(k);return yes;}();
 return !pe&&!highContrast&&glideOn();}
#ifdef FIXMERE_MOTION_TEST
inline double motionClock=0; // the tests move the clock themselves
inline double motionMs(){return motionClock;}
#else
inline double motionMs(){LARGE_INTEGER now,rate;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&rate);return double(now.QuadPart)*1000/double(rate.QuadPart);}
#endif
inline double easeOut(double t){t=1-std::clamp(t,0.,1.);return 1-t*t*t;}
inline COLORREF blend(COLORREF a,COLORREF b,double t){auto c=[&](int x,int y){return BYTE(x+(y-x)*t+.5);};return RGB(c(GetRValue(a),GetRValue(b)),c(GetGValue(a),GetGValue(b)),c(GetBValue(a),GetBValue(b)));}
// The pill gathers speed before it slows down: with a plain ease-out it jumped a fifth of the way in the first frame.
inline double glideEase(double t){return easeOut(std::pow(std::clamp(t,0.,1.),1.5));}
struct Tab {HWND w;RECT at;};
struct Glide {std::vector<Tab> row;HWND target=nullptr,parent=nullptr;RECT from{},to{};double start=0;bool plain=false;}; // start 0: waits for the first tick, so work done by the click does not eat the motion; rects in the parent's client pixels
inline Glide& glide(){static Glide g;return g;} // one row moves at a time: the user can only press one
constexpr double GlideMs=240,ToggleMs=160;constexpr UINT_PTR GlideTimer=0x46474C,ToggleTimer=0x465447;
inline RECT inParent(HWND c){RECT r{};GetWindowRect(c,&r);MapWindowPoints(nullptr,GetParent(c),reinterpret_cast<POINT*>(&r),2);return r;}
inline double glideShare(){auto& g=glide();return g.start?std::clamp((motionMs()-g.start)/GlideMs,0.,1.):0;}
inline RECT glideNow(){auto& g=glide();const double t=glideEase(glideShare());auto at=[&](LONG a,LONG b){return LONG(std::lround(a+(b-a)*t));};return {at(g.from.left,g.to.left),at(g.from.top,g.to.top),at(g.from.right,g.to.right),at(g.from.bottom,g.to.bottom)};}
inline bool same(const RECT& a,const RECT& b){return EqualRect(&a,&b)!=FALSE;}
// A row that moved (resize, scroll, DPI), was hidden or disabled, or motion turned off: from then on everything paints at rest, and the next tick ends the glide.
inline bool glideLive(){auto& g=glide();if(!g.target||!IsWindowEnabled(g.target)||!motionOn())return false;for(auto& t:g.row)if(!IsWindowVisible(t.w)||!same(inParent(t.w),t.at))return false;return true;}
inline bool gliding(HWND c){auto& g=glide();return g.target&&std::any_of(g.row.begin(),g.row.end(),[c](const Tab& t){return t.w==c;})&&glideLive();}
inline HWND glideParent(){return glideLive()?glide().parent:nullptr;}
inline RECT glideArea(){RECT all{};for(auto& t:glide().row)UnionRect(&all,&all,&t.at);return all;}
inline bool drawButtonDirect(LPARAM);
// The whole row in the parent's pixels: the buttons at rest, the pill over them, then the captions on top of the pill.
inline void drawGlide(HDC dc){auto& g=glide();const RECT all=glideArea();HBRUSH back=CreateSolidBrush(surfaceBack(g.target));FillRect(dc,&all,back);DeleteObject(back);
 auto flags=[](HWND c)->UINT{return (IsWindowEnabled(c)?0:ODS_DISABLED)|(SendMessageW(c,BM_GETSTATE,0,0)&BST_PUSHED?ODS_SELECTED:0)|(GetFocus()==c&&!(SendMessageW(c,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)?ODS_FOCUS:0);};
 POINT origin{};GetViewportOrgEx(dc,&origin);g.plain=true;for(auto& [c,at]:g.row){DRAWITEMSTRUCT p{};p.CtlType=ODT_BUTTON;p.hwndItem=c;p.hDC=dc;p.rcItem={0,0,at.right-at.left,at.bottom-at.top};p.itemState=flags(c)&~UINT(ODS_FOCUS);
  const int one=SaveDC(dc);SetViewportOrgEx(dc,origin.x+at.left,origin.y+at.top,nullptr);IntersectClipRect(dc,0,0,p.rcItem.right,p.rcItem.bottom);drawButtonDirect(LPARAM(&p));RestoreDC(dc,one);}g.plain=false;
 // On the way the dark outline softens so it does not cut through the letters, and the fill turns to what the button under the pointer has at rest.
 const RECT pill=glideNow();const double t=glideEase(glideShare());const COLORREF end=flags(g.target)&ODS_SELECTED?RGB(214,230,245):GetPropW(g.target,L"FixmereHover")?RGB(222,236,249):tintAccent();
 const int edge=SaveDC(dc);IntersectClipRect(dc,pill.left,pill.top,pill.right,pill.bottom); // a button cuts the outer part of its outline off as well
 roundRect(dc,pill,d(6),blend(tintAccent(),end,t),blend(accent,tintAccent(),.72*std::sin(3.14159265*t)),float(d(2)));RestoreDC(dc,edge);
 const int state=SaveDC(dc);SelectObject(dc,body);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,accent);for(auto& [c,at]:g.row){RECT r=at;wchar_t caption[256]{};GetWindowTextW(c,caption,256);
  if(flags(c)&ODS_FOCUS){RECT focus=r;InflateRect(&focus,-d(4),-d(4));DrawFocusRect(dc,&focus);}
  const int one=SaveDC(dc);IntersectClipRect(dc,pill.left,pill.top,pill.right,pill.bottom);InflateRect(&r,-d(8),0);DrawTextW(dc,caption,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);RestoreDC(dc,one);}
 RestoreDC(dc,state);}
// One copy to the screen, gaps and buttons together, so no part of the pill runs ahead. Then wait for the screen's next refresh: one step per refresh.
inline void glideFrame(){HWND parent=glide().parent;const RECT all=glideArea();const int w=all.right-all.left,h=all.bottom-all.top;HDC dc=parent&&w>0&&h>0?GetDCEx(parent,nullptr,DCX_CACHE|DCX_CLIPSIBLINGS):nullptr;if(!dc)return;
 HDC mem=CreateCompatibleDC(dc);HBITMAP bmp=CreateCompatibleBitmap(dc,w,h);auto old=SelectObject(mem,bmp);SetViewportOrgEx(mem,-all.left,-all.top,nullptr);drawGlide(mem);SetViewportOrgEx(mem,0,0,nullptr);BitBlt(dc,all.left,all.top,w,h,mem,0,0,SRCCOPY);
 SelectObject(mem,old);DeleteObject(bmp);DeleteDC(mem);ReleaseDC(parent,dc);GdiFlush();
 static const auto flush=[]{HMODULE m=LoadLibraryExW(L"dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);return m?reinterpret_cast<HRESULT(WINAPI*)()>(reinterpret_cast<void*>(GetProcAddress(m,"DwmFlush"))):nullptr;}();if(flush)flush();}
// Puts the row at rest: nothing of the moving pill stays in the gaps or on the buttons.
inline void glideEnd(HWND only){auto& g=glide();if(!g.target||(only&&std::none_of(g.row.begin(),g.row.end(),[only](const Tab& t){return t.w==only;})))return;
 const bool still=!only&&glideLive();const Glide was=std::move(g);g=Glide{};KillTimer(was.target,GlideTimer);RECT all{};for(auto& t:was.row)UnionRect(&all,&all,&t.at); // cleared first: every paint below is at rest
 if(still){if(HDC dc=GetDCEx(was.parent,nullptr,DCX_CACHE|DCX_CLIPCHILDREN|DCX_CLIPSIBLINGS)){HBRUSH back=CreateSolidBrush(surfaceBack(was.target));FillRect(dc,&all,back);DeleteObject(back);ReleaseDC(was.parent,dc);}}
 else{InvalidateRect(was.parent,&all,FALSE);for(auto& t:was.row)if(t.w!=only&&IsWindow(t.w)){const RECT now=inParent(t.w);UnionRect(&all,&all,&now);}InvalidateRect(was.parent,&all,FALSE);}
 for(auto& t:was.row)if(t.w!=only&&IsWindow(t.w))InvalidateRect(t.w,nullptr,FALSE);}
inline void CALLBACK glideTick(HWND w,UINT,UINT_PTR id,DWORD){auto& g=glide();if(g.target!=w){KillTimer(w,id);return;}if(!g.start)g.start=motionMs();if(motionMs()-g.start>=GlideMs||!glideLive())glideEnd();else glideFrame();}
inline bool drawButtonDirect(LPARAM lp){auto p=(DRAWITEMSTRUCT*)lp;if(!p||p->CtlType!=ODT_BUTTON)return false;bool disabled=(p->itemState&ODS_DISABLED)!=0,primary=GetPropW(p->hwndItem,L"FixmerePrimary")!=nullptr,hot=GetPropW(p->hwndItem,L"FixmereHover")!=nullptr,pressed=(p->itemState&ODS_SELECTED)!=0,danger=primary&&GetPropW(p->hwndItem,L"FixmereDanger")!=nullptr,chosen=!primary&&GetPropW(p->hwndItem,L"FixmereSelected")!=nullptr; // FixmereSelected: the chosen one of a group (accent outline, tinted fill); FixmerePrimary stays the main action
 if(GetPropW(p->hwndItem,L"FixmereTile")){drawTile(p,hot,pressed,disabled);return true;}
 // Rounded buttons: hover and press deepen the fill; disabled buttons fade instead of turning grey and heavy.
 COLORREF back=surfaceBack(p->hwndItem);
 // FixmereLink: a quiet accent text action (a card's direct link); hover and press tint it.
 if(GetPropW(p->hwndItem,L"FixmereLink")){HBRUSH b=CreateSolidBrush(back);FillRect(p->hDC,&p->rcItem,b);DeleteObject(b);RECT r=p->rcItem;
  const auto linkGlyph=(wchar_t)(INT_PTR)GetPropW(p->hwndItem,L"FixmereLinkGlyph");
  if(linkGlyph||GetPropW(p->hwndItem,L"FixmereLinkPill"))roundRect(p->hDC,r,d(8),highContrast?GetSysColor(COLOR_WINDOW):disabled?white:pressed?RGB(214,230,245):hot?tintAccent():RGB(248,250,252),highContrast?GetSysColor(COLOR_WINDOWTEXT):!disabled&&hot?RGB(140,172,204):hairline());
  else if(!disabled&&(hot||pressed)&&!highContrast)roundRect(p->hDC,r,d(6),pressed?RGB(214,230,245):tintAccent(),CLR_NONE);
  const COLORREF linkInk=highContrast?GetSysColor(disabled?COLOR_GRAYTEXT:COLOR_HOTLIGHT):disabled?RGB(146,157,168):accent;
  SetBkMode(p->hDC,TRANSPARENT);SetTextColor(p->hDC,linkInk);auto old=SelectObject(p->hDC,strong);wchar_t caption[128]{};GetWindowTextW(p->hwndItem,caption,128);
  if(linkGlyph){RECT g{r.left+d(8),r.top,r.left+d(30),r.bottom};glyph(p->hDC,g,linkGlyph,linkInk,14);SetTextColor(p->hDC,linkInk);SelectObject(p->hDC,strong);RECT t{g.right+d(4),r.top,r.right-d(8),r.bottom};DrawTextW(p->hDC,caption,-1,&t,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);}
  else DrawTextW(p->hDC,caption,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(p->hDC,old);
  if((p->itemState&ODS_FOCUS)&&!(p->itemState&ODS_NOFOCUSRECT)){RECT focus=r;InflateRect(&focus,-d(2),-d(2));DrawFocusRect(p->hDC,&focus);}return true;}
 if(auto glyph=(wchar_t)(INT_PTR)GetPropW(p->hwndItem,L"FixmereGlyph")){HBRUSH b=CreateSolidBrush(back);FillRect(p->hDC,&p->rcItem,b);DeleteObject(b);RECT r=p->rcItem;
  const bool outlined=GetPropW(p->hwndItem,L"FixmereGlyphOutline")!=nullptr;
  const bool filled=outlined&&primary;
  const auto buttonInk=highContrast?GetSysColor(disabled?COLOR_GRAYTEXT:filled?COLOR_HIGHLIGHTTEXT:COLOR_WINDOWTEXT):
      disabled?RGB(146,157,168):filled?RGB(255,255,255):ink;
  if(filled&&!disabled)roundRect(p->hDC,r,d(6),highContrast?GetSysColor(COLOR_HIGHLIGHT):pressed?RGB(12,54,92):hot?RGB(19,69,116):accent,CLR_NONE);
  else if(outlined||(!disabled&&(hot||pressed)))roundRect(p->hDC,r,d(6),
      highContrast?GetSysColor(COLOR_WINDOW):disabled?back:pressed?RGB(220,228,236):hot?tintAccent():white,
      highContrast?GetSysColor(COLOR_WINDOWTEXT):outlined?hairline():CLR_NONE);SetBkMode(p->hDC,TRANSPARENT);wchar_t caption[128]{};GetWindowTextW(p->hwndItem,caption,128);RECT t=r;t.left+=d(8);
  const bool bare=glyphs&&GetPropW(p->hwndItem,L"FixmereGlyphOnly"); // icon only; a tooltip names it
  if(glyphs){auto old=SelectObject(p->hDC,glyphs);SetTextColor(p->hDC,highContrast||filled||disabled?buttonInk:GetPropW(p->hwndItem,L"FixmereGlyphColor")?COLORREF((UINT_PTR)GetPropW(p->hwndItem,L"FixmereGlyphColor")&0xffffff):accent);RECT g=bare?r:t;if(!bare)g.right=g.left+d(20);DrawTextW(p->hDC,&glyph,1,&g,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);SelectObject(p->hDC,old);t.left+=d(26);}if(bare)caption[0]=0;
  auto old=SelectObject(p->hDC,body);SetTextColor(p->hDC,buttonInk);DrawTextW(p->hDC,caption,-1,&t,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(p->hDC,old);
  if((p->itemState&ODS_FOCUS)&&!(p->itemState&ODS_NOFOCUSRECT)){RECT focus=r;InflateRect(&focus,-d(2),-d(2));DrawFocusRect(p->hDC,&focus);}return true;}
 if(GetPropW(p->hwndItem,L"FixmereNav")){bool selected=primary;HBRUSH b=CreateSolidBrush(back);FillRect(p->hDC,&p->rcItem,b);DeleteObject(b);RECT r=p->rcItem;
  if(highContrast){if(selected){HBRUSH s=CreateSolidBrush(GetSysColor(COLOR_HIGHLIGHT));FillRect(p->hDC,&r,s);DeleteObject(s);}}
  else if(selected||hot||pressed)roundRect(p->hDC,r,d(6),selected?white:pressed?RGB(222,229,236):RGB(230,236,242),selected?RGB(218,225,232):CLR_NONE);
  if(selected&&!highContrast){RECT bar{r.left+d(1),r.top+(r.bottom-r.top-d(18))/2,r.left+d(4),r.top+(r.bottom-r.top+d(18))/2};roundRect(p->hDC,bar,d(2),accent,CLR_NONE);}
  SetBkMode(p->hDC,TRANSPARENT);SetTextColor(p->hDC,highContrast?GetSysColor(selected?COLOR_HIGHLIGHTTEXT:disabled?COLOR_GRAYTEXT:COLOR_WINDOWTEXT):disabled?RGB(146,157,168):selected?ink:muted);auto oldFont=SelectObject(p->hDC,body);wchar_t caption[256]{};GetWindowTextW(p->hwndItem,caption,256);RECT t=r;t.left+=d(44);t.right-=d(8);DrawTextW(p->hDC,caption,-1,&t,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(p->hDC,oldFont);
  if((p->itemState&ODS_FOCUS)&&!(p->itemState&ODS_NOFOCUSRECT)){RECT focus=r;InflateRect(&focus,-d(3),-d(3));DrawFocusRect(p->hDC,&focus);}return true;}
 // Danger (red) marks primary actions that erase data.
 COLORREF fill=danger?(disabled?fixmere_colors::ref(fixmere_colors::dangerOff):pressed?fixmere_colors::ref(fixmere_colors::dangerDown):hot?fixmere_colors::ref(fixmere_colors::dangerHot):fixmere_colors::ref(fixmere_colors::danger)):primary?(disabled?fixmere_colors::ref(fixmere_colors::accentOff):pressed?fixmere_colors::ref(fixmere_colors::accentDown):hot?fixmere_colors::ref(fixmere_colors::accentHot):accent):(disabled?white:pressed?fixmere_colors::ref(fixmere_colors::buttonDown):hot?fixmere_colors::ref(fixmere_colors::buttonHot):white);
 COLORREF fg=primary?white:disabled?fixmere_colors::ref(fixmere_colors::textOff):ink;COLORREF edge=primary?fill:disabled?fixmere_colors::ref(fixmere_colors::buttonOff):hot||pressed?fixmere_colors::ref(fixmere_colors::buttonEdgeHot):fixmere_colors::ref(fixmere_colors::buttonEdge);
 if(chosen&&!highContrast)SetPropW(p->hwndItem,L"FixmereGlides",(HANDLE)1); // a tool that paints its own cards gets here only in high contrast, so its row does not glide
 if(glide().plain)chosen=false;
 else if(gliding(p->hwndItem)){const RECT at=inParent(p->hwndItem);const int state=SaveDC(p->hDC);POINT o{};GetViewportOrgEx(p->hDC,&o);IntersectClipRect(p->hDC,p->rcItem.left,p->rcItem.top,p->rcItem.right,p->rcItem.bottom);SetViewportOrgEx(p->hDC,o.x-at.left+p->rcItem.left,o.y-at.top+p->rcItem.top,nullptr);drawGlide(p->hDC);RestoreDC(p->hDC,state);return true;}
 if(chosen){fill=disabled?tintAccent():pressed?RGB(214,230,245):hot?RGB(222,236,249):tintAccent();fg=disabled?RGB(146,157,168):accent;edge=disabled?RGB(156,178,198):accent;}
 if(highContrast){back=GetSysColor(COLOR_WINDOW);fill=GetSysColor(disabled?COLOR_BTNFACE:primary?COLOR_HIGHLIGHT:COLOR_WINDOW);fg=GetSysColor(disabled?COLOR_GRAYTEXT:primary?COLOR_HIGHLIGHTTEXT:COLOR_WINDOWTEXT);edge=GetSysColor(chosen?COLOR_HIGHLIGHT:COLOR_WINDOWTEXT);}
 HBRUSH b=CreateSolidBrush(back);FillRect(p->hDC,&p->rcItem,b);DeleteObject(b);roundRect(p->hDC,p->rcItem,d(6),fill,edge,chosen?float(d(highContrast?3:2)):1.f);
 SetBkMode(p->hDC,TRANSPARENT);SetTextColor(p->hDC,fg);auto oldFont=SelectObject(p->hDC,body);wchar_t caption[256]{};GetWindowTextW(p->hwndItem,caption,256);RECT r=p->rcItem;InflateRect(&r,-d(8),0);DrawTextW(p->hDC,caption,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(p->hDC,oldFont);if((p->itemState&ODS_FOCUS)&&!(p->itemState&ODS_NOFOCUSRECT)){RECT focus=p->rcItem;InflateRect(&focus,-d(4),-d(4));SetTextColor(p->hDC,fg);DrawFocusRect(p->hDC,&focus);}return true;
}
// Every owner-drawn button (tiles included) paints into a memory bitmap and is copied in one step, so a repaint while the page moves never shows a half-drawn button.
inline bool drawButton(LPARAM lp){auto p=(DRAWITEMSTRUCT*)lp;if(!p||p->CtlType!=ODT_BUTTON)return false;bool drawn=false;COLORREF lastText=CLR_INVALID;buffered(p,[&](DRAWITEMSTRUCT* q){drawn=drawButtonDirect(reinterpret_cast<LPARAM>(q));lastText=GetTextColor(q->hDC);});if(lastText!=CLR_INVALID)SetTextColor(p->hDC,lastText);return drawn;} // the text colour stays set on the caller's DC, as before
// ---- shared kit (Fable review batch 0) ----
// One chosen segment in a row of tab buttons: accent outline and tinted fill, never the primary style.
inline void choose(HWND* group,int n,int chosen){
 HWND before=nullptr,after=chosen>=0&&chosen<n?group[chosen]:nullptr;for(int i=0;i<n;++i)if(group[i]&&i!=chosen&&GetPropW(group[i],L"FixmereSelected"))before=group[i];
 if(before){auto& g=glide();const RECT was=inParent(before),start=gliding(before)&&g.target==before?glideNow():was,to=after?inParent(after):RECT{};
  if(after&&to.top==was.top&&(gliding(before)||GetPropW(before,L"FixmereGlides"))&&IsWindowVisible(before)&&IsWindowVisible(after)&&motionOn()){
   if(g.target==before&&glideLive())KillTimer(before,GlideTimer);else glideEnd();
   g.row.clear();for(int i=0;i<n;++i)if(group[i]&&IsWindowVisible(group[i])&&inParent(group[i]).top==to.top)g.row.push_back({group[i],inParent(group[i])});
   g.target=after;g.parent=GetParent(after);g.from=start;g.to=to;g.start=0;if(!SetTimer(after,GlideTimer,10,glideTick))g.target=nullptr;}
  else if(g.target==before)glideEnd();}
 for(int i=0;i<n;++i){if(!group[i])continue;if(i==chosen)SetPropW(group[i],L"FixmereSelected",(HANDLE)1);else RemovePropW(group[i],L"FixmereSelected");InvalidateRect(group[i],nullptr,FALSE);
  const auto told=HANDLE(INT_PTR(i==chosen?2:1));if(GetPropW(group[i],L"FixmereChoice")!=told){SetPropW(group[i],L"FixmereChoice",told);radioState(group[i]);}}}
// Quiet icon + label button (no outline); the glyph takes `colour`. bare: icon only, name it with a tooltip.
inline HWND glyphButton(HWND w,const wchar_t* label,int id,wchar_t g,COLORREF colour=RGB(20,83,135),bool bare=false){HWND c=button(w,label,id);SetPropW(c,L"FixmereGlyph",(HANDLE)(INT_PTR)g);SetPropW(c,L"FixmereGlyphColor",(HANDLE)(UINT_PTR)(colour|0x1000000));if(bare)SetPropW(c,L"FixmereGlyphOnly",(HANDLE)1);return c;}
// A key figure: the value large in the tone colour (level -1: ink), its label small and muted underneath.
inline void stat(HDC dc,RECT r,const std::wstring& value,const std::wstring& label,int level){COLORREF tint,strongColor;tone(std::max(level,0),tint,strongColor);SetBkMode(dc,TRANSPARENT);
 RECT top=r,bottom=r;top.bottom=r.top+(r.bottom-r.top)*3/5;bottom.top=top.bottom;auto old=SelectObject(dc,section);SetTextColor(dc,level<0?ink:strongColor);DrawTextW(dc,value.c_str(),-1,&top,DT_LEFT|DT_BOTTOM|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
 SelectObject(dc,captionFont);SetTextColor(dc,muted);DrawTextW(dc,label.c_str(),-1,&bottom,DT_LEFT|DT_TOP|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(dc,old);}
inline void cue(HWND edit,const wchar_t* text){SendMessageW(edit,EM_SETCUEBANNER,TRUE,LPARAM(text));}
// Scroll a surface window's content up by dy pixels without a layout pass or an erase: every child moves by dy in one
// batch (no redraw), then the window repaints once. The painted card and field rects move too, so no stale outline is
// left behind (the ghosting seen when scrolling up). Use with WS_EX_COMPOSITED so the repaint reaches the screen whole.
// A layout that places at d(y-scroll) puts a child at d(y-from); the same child at `to` is at d(y-to), which can differ from
// pixel+d(from)-d(to) by one pixel at 125% and 175%. d() is one-to-one, so recover y-from from the pixel and place it again.
inline int scrolled(int pixel,int from,int to){const int guess=MulDiv(pixel,96,(int)dpi);for(int k=guess-1;k<=guess+1;++k)if(d(k)==pixel)return d(k+from-to);return pixel+d(from)-d(to);}
inline void scrollBy(HWND w,int dy,bool(*pinned)(HWND)=nullptr,int from=0,int to=0){if(!w||(!dy&&from==to))return;
 auto moved=[&](LONG v)->LONG{return from==to?v-dy:scrolled(v,from,to);};
 for(auto& e:cardList())if(e.first==w){e.second.top=moved(e.second.top);e.second.bottom=moved(e.second.bottom);}
 for(auto& f:fieldList())if(GetParent(f.first)==w){f.second.top=moved(f.second.top);f.second.bottom=moved(f.second.bottom);}
 // A full repaint per glide step takes 10-30 ms, longer than a DWM frame, so DWM shows half-painted steps (doubled headings, cut cards).
 // Without pinned children or WS_EX_COMPOSITED, shift the pixels in one blit and repaint only the exposed strip and the children d() rounding puts 1 px off.
 if(!pinned&&!(GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_COMPOSITED)){const int D=from==to?dy:d(to)-d(from);std::vector<std::pair<HWND,LONG>> off;
  for(HWND c=GetWindow(w,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)){RECT r{};GetWindowRect(c,&r);MapWindowPoints(nullptr,w,reinterpret_cast<POINT*>(&r),2);if(moved(r.top)!=r.top-D)off.push_back({c,moved(r.top)});}
  ScrollWindowEx(w,0,-D,nullptr,nullptr,nullptr,nullptr,SW_SCROLLCHILDREN|SW_INVALIDATE);
  for(auto&e:off){RECT r{};GetWindowRect(e.first,&r);MapWindowPoints(nullptr,w,reinterpret_cast<POINT*>(&r),2);SetWindowPos(e.first,nullptr,r.left,e.second,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);}
  RedrawWindow(w,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);return;} // shortcut: card outlines are blitted by D, so one may sit 1 px off until the next full paint
 int n=0;for(HWND c=GetWindow(w,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT))++n;
 HDWP batch=BeginDeferWindowPos(std::max(n,1));
 for(HWND c=GetWindow(w,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)){if(pinned&&pinned(c))continue;RECT r{};GetWindowRect(c,&r);MapWindowPoints(nullptr,w,reinterpret_cast<POINT*>(&r),2);if(batch)batch=DeferWindowPos(batch,c,nullptr,r.left,moved(r.top),0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW|SWP_NOCOPYBITS);else SetWindowPos(c,nullptr,r.left,moved(r.top),0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW);}
 if(batch)EndDeferWindowPos(batch);
 RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|((GetWindowLongW(w,GWL_EXSTYLE)&WS_EX_COMPOSITED)?0:RDW_UPDATENOW));} // one repaint, no erase; a composited window paints it in its own pass, as a single frame
// A composited window re-renders itself whenever any child repaints, and a list view's header (hot tracking, focus) then blanks now and
// then, even when nothing is touched. So a window turns WS_EX_COMPOSITED on only while no list is showing; scrollBy repaints either way.
inline void composite(HWND w,bool on){const LONG_PTR ex=GetWindowLongPtrW(w,GWL_EXSTYLE),want=on?(ex|WS_EX_COMPOSITED):(ex&~LONG_PTR(WS_EX_COMPOSITED));if(want!=ex)SetWindowLongPtrW(w,GWL_EXSTYLE,want);}
// Page scroll for layouts that place at d(y-scroll): from and to are the old and new scroll positions in DIPs.
inline void scrollPage(HWND w,int from,int to,bool(*pinned)(HWND)=nullptr){scrollBy(w,d(to)-d(from),pinned,from,to);}
// Wheel glide: each tick moves a third of the remaining distance (at least one unit) toward the target; when Windows'
// client-area animation is off, or the wheel is a precision touchpad (deltas not multiples of WHEEL_DELTA, already smooth),
// the move is applied at once. glideStep() returns the next position.
inline bool glideOn(){BOOL on=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&on,0);return on!=FALSE;}
inline int glideStep(int current,int target){const int left=target-current;if(!left)return current;const int move=left/3;return current+(move?move:(left>0?1:-1));}
// A window with no page scroll hands the wheel to its list wherever the pointer is; the guard stops a list that passes it back up.
inline LRESULT forwardWheel(HWND list,UINT m,WPARAM a,LPARAM b){static bool in=false;if(!in){in=true;SendMessageW(list,m,a,b);in=false;}return 0;}
struct Slide {int was=-1;bool moving=false;double from=0,start=0;}; // was: the state last drawn, -1 before the first paint; start 0 waits for the first tick, like Glide
inline Slide* slideOf(HWND w){return static_cast<Slide*>(GetPropW(w,L"FixmereSlide"));}
inline double slideNow(const Slide& s){return s.moving?s.from+(s.was-s.from)*(s.start?easeOut((motionMs()-s.start)/ToggleMs):0):s.was;}
inline void CALLBACK slideTick(HWND w,UINT,UINT_PTR id,DWORD){auto* s=slideOf(w);if(!s||!s->moving){KillTimer(w,id);return;}if(!s->start)s->start=motionMs();if(motionMs()-s->start>=ToggleMs){s->moving=false;KillTimer(w,id);}
 RECT r{};GetClientRect(w,&r);r.right=std::min<LONG>(r.right,d(40));InvalidateRect(w,&r,FALSE);UpdateWindow(w);}
inline LRESULT CALLBACK slideProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR){if(m==BM_SETCHECK&&!IsWindowVisible(w))if(auto* s=slideOf(w)){s->was=-1;s->moving=false;} /* set while hidden: shown at rest */
 if(m==WM_NCDESTROY){KillTimer(w,ToggleTimer);delete static_cast<Slide*>(RemovePropW(w,L"FixmereSlide"));RemoveWindowSubclass(w,slideProc,id);}return DefSubclassProc(w,m,a,b);}
// 0 = off, 1 = on, between = sliding. A change starts from where the knob is now, so a quick second press does not jump.
inline double slidePosition(HWND w,bool on){auto* s=slideOf(w);if(!s)return on;if(s->moving&&!motionOn())s->moving=false;if(s->was!=int(on)){const double from=slideNow(*s);s->moving=s->was>=0&&motionOn()&&SetTimer(w,ToggleTimer,10,slideTick);s->from=from;s->start=0;s->was=on;}return slideNow(*s);}
// Checkboxes drawn as switches through comctl6 custom draw. The control stays a real checkbox, so the
// keyboard, BM_GETCHECK / BM_SETCHECK and screen readers work as before.
inline void toggle(HWND c){SetPropW(c,L"FixmereToggle",(HANDLE)1);if(c&&!slideOf(c)){auto* s=new Slide;if(!SetPropW(c,L"FixmereSlide",s)||!SetWindowSubclass(c,slideProc,0x4654,0)){RemovePropW(c,L"FixmereSlide");delete s;}}} // without it the switch still works, at once
inline bool customDraw(LPARAM lp,LRESULT&result){auto c=reinterpret_cast<NMCUSTOMDRAW*>(lp);if(c->hdr.code!=NM_CUSTOMDRAW||!GetPropW(c->hdr.hwndFrom,L"FixmereToggle"))return false;result=CDRF_DODEFAULT;if(c->dwDrawStage!=CDDS_PREPAINT)return true;
 HWND b=c->hdr.hwndFrom;RECT r{};GetClientRect(b,&r);HDC dc=c->hdc;const bool on=SendMessageW(b,BM_GETCHECK,0,0)==BST_CHECKED,disabled=!IsWindowEnabled(b),hot=(c->uItemState&CDIS_HOT)!=0,focus=(c->uItemState&CDIS_FOCUS)!=0&&!(SendMessageW(b,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
 const int h=d(20),w=d(36),top=(r.top+r.bottom-h)/2;const RECT track{r.left+d(1),top,r.left+d(1)+w,top+h};
 HBRUSH back=CreateSolidBrush(surfaceBack(b));RECT text=r;text.left=std::min(r.right,LONG(track.right+d(2)));FillRect(dc,&text,back);
 {const double p=slidePosition(b,on);const RECT cell{r.left,r.top,text.left,r.bottom};const int cw=std::max<int>(1,cell.right-cell.left),ch=std::max<int>(1,cell.bottom-cell.top);
  HDC mem=CreateCompatibleDC(dc);HBITMAP bmp=CreateCompatibleBitmap(dc,cw,ch);auto was=SelectObject(mem,bmp);SetViewportOrgEx(mem,-cell.left,-cell.top,nullptr);FillRect(mem,&cell,back);
  const COLORREF onFill=disabled?RGB(168,188,206):hot?RGB(15,69,114):accent,offEdge=disabled?RGB(214,220,226):hot?RGB(96,114,132):controlEdge();
  COLORREF fill=blend(white,onFill,p),edge=blend(offEdge,onFill,p),dot=blend(disabled?RGB(200,208,216):offEdge,white,p);
  if(highContrast){fill=GetSysColor(on?COLOR_HIGHLIGHT:COLOR_WINDOW);edge=GetSysColor(COLOR_WINDOWTEXT);dot=GetSysColor(on?COLOR_HIGHLIGHTTEXT:disabled?COLOR_GRAYTEXT:COLOR_WINDOWTEXT);}
  roundRect(mem,track,h/2,fill,edge,1.3f);
  // The knob goes from its place at rest on one side to the other; halfway it is longest and a little flatter.
  const double squash=std::sin(3.14159265*p),grow=d(5)*squash,flat=d(1)*squash,kOff=d(10),kOn=d(12),k=kOff+(kOn-kOff)*p;
  const double mid=(track.left+d(5)+kOff/2.0)+((track.right-d(4)-kOn/2.0)-(track.left+d(5)+kOff/2.0))*p;
  RECT knob{LONG(std::lround(mid-(k+grow)/2)),0,0,0};knob.right=knob.left+LONG(std::lround(k+grow));const int kh=int(std::lround(k-flat));knob.top=top+(h-kh)/2;knob.bottom=knob.top+kh;
  roundRect(mem,knob,kh/2,dot,CLR_NONE);SetViewportOrgEx(mem,0,0,nullptr);BitBlt(dc,cell.left,cell.top,cw,ch,mem,0,0,SRCCOPY);SelectObject(mem,was);DeleteObject(bmp);DeleteDC(mem);}
 DeleteObject(back);
 wchar_t caption[256]{};GetWindowTextW(b,caption,256);RECT t{track.right+d(10),r.top,r.right,r.bottom};auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(b,WM_GETFONT,0,0)));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,highContrast?GetSysColor(disabled?COLOR_GRAYTEXT:COLOR_WINDOWTEXT):disabled?RGB(146,157,168):ink);
 const UINT lines=(GetWindowLongW(b,GWL_STYLE)&BS_MULTILINE)?DT_WORDBREAK:DT_SINGLELINE|DT_END_ELLIPSIS; // BS_MULTILINE: a long label wraps beside the switch instead of being cut
 RECT f=t;DrawTextW(dc,caption,-1,&f,DT_LEFT|DT_CALCRECT|DT_NOPREFIX|(lines&~DT_END_ELLIPSIS));f.right=std::min(f.right,t.right);OffsetRect(&f,0,std::max<LONG>(0,(r.bottom-r.top-(f.bottom-f.top))/2));if(lines&DT_SINGLELINE)f=t;
 DrawTextW(dc,caption,-1,&f,DT_LEFT|DT_NOPREFIX|lines|((lines&DT_SINGLELINE)?DT_VCENTER:0));
 if(focus){RECT fr=t;DrawTextW(dc,caption,-1,&fr,DT_LEFT|DT_CALCRECT|DT_NOPREFIX|(lines&~DT_END_ELLIPSIS));fr.right=std::min(fr.right,t.right);OffsetRect(&fr,0,std::max<LONG>(0,(r.bottom-r.top-(fr.bottom-fr.top))/2));InflateRect(&fr,d(3),d(1));DrawFocusRect(dc,&fr);}
 SelectObject(dc,old);result=CDRF_SKIPDEFAULT;return true;}
// The part of a report list below its last row or group; empty when there is none, or no row at all (Windows writes its own text there).
inline RECT emptyBelowRows(HWND list){
 RECT r{},row{};const int n=int(SendMessageW(list,LVM_GETITEMCOUNT,0,0));if(!n||(GetWindowLongW(list,GWL_STYLE)&LVS_TYPEMASK)!=LVS_REPORT)return {};
 GetClientRect(list,&r);
 if(SendMessageW(list,LVM_ISGROUPVIEWENABLED,0,0)){
  LONG end=0;const int groups=int(SendMessageW(list,LVM_GETGROUPCOUNT,0,0));
  for(int i=0;i<groups;++i){LVGROUP g{};g.cbSize=sizeof(g);g.mask=LVGF_GROUPID;RECT at{};at.top=LVGGR_GROUP;
   if(SendMessageW(list,LVM_GETGROUPINFOBYINDEX,i,reinterpret_cast<LPARAM>(&g))&&SendMessageW(list,LVM_GETGROUPRECT,g.iGroupId,reinterpret_cast<LPARAM>(&at)))end=std::max(end,at.bottom);}
  if(!end)return {};r.top=end;
 }else{row.left=LVIR_BOUNDS;if(!SendMessageW(list,LVM_GETITEMRECT,n-1,reinterpret_cast<LPARAM>(&row)))return {};r.top=row.bottom;}
 if(r.top<0||r.top>=r.bottom)return {};return r;}
// Report lists: a quiet header (muted semibold text on white, one hairline under it) instead of the stock chrome.
inline LRESULT CALLBACK listProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR){
 if(m==WM_NOTIFY){auto c=reinterpret_cast<NMCUSTOMDRAW*>(b);HWND header=reinterpret_cast<HWND>(SendMessageW(w,LVM_GETHEADER,0,0));if(c->hdr.hwndFrom==header&&c->hdr.code==NM_CUSTOMDRAW){
  auto paint=[&](RECT r){HBRUSH p=CreateSolidBrush(white);FillRect(c->hdc,&r,p);DeleteObject(p);RECT l{r.left,r.bottom-1,r.right,r.bottom};HBRUSH h=CreateSolidBrush(highContrast?GetSysColor(COLOR_WINDOWTEXT):RGB(222,228,234));FillRect(c->hdc,&l,h);DeleteObject(h);};
  if(c->dwDrawStage==CDDS_PREPAINT){RECT r{};GetClientRect(header,&r);paint(r);return CDRF_NOTIFYITEMDRAW|CDRF_NOTIFYPOSTPAINT;}
  if(c->dwDrawStage==CDDS_ITEMPREPAINT){RECT r=c->rc;paint(r);wchar_t text[128]{};HDITEMW item{};item.mask=HDI_TEXT|HDI_FORMAT;item.pszText=text;item.cchTextMax=128;SendMessageW(header,HDM_GETITEMW,c->dwItemSpec,reinterpret_cast<LPARAM>(&item));
   const bool right=(item.fmt&HDF_JUSTIFYMASK)==HDF_RIGHT; // a number column's title sits over its right-aligned values
   auto old=SelectObject(c->hdc,strong);SetBkMode(c->hdc,TRANSPARENT);SetTextColor(c->hdc,muted);r.left+=d(right?4:c->dwItemSpec?8:10);r.right-=d(right?7:4);
   const int sorted=item.fmt&(HDF_SORTUP|HDF_SORTDOWN),room=sorted?d(14):0;if(right)r.left+=room;else r.right-=room; // the sort arrow keeps its place beside a shortened title
   DrawTextW(c->hdc,text,-1,&r,(right?DT_RIGHT:DT_LEFT)|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
   if(sorted){SIZE s{};GetTextExtentPoint32W(c->hdc,text,int(wcslen(text)),&s);const LONG x=right?std::max(r.left,r.right-s.cx)-room:std::min(r.right,r.left+s.cx);glyph(c->hdc,RECT{x,r.top,x+room,r.bottom},sorted&HDF_SORTUP?wchar_t(0xE70E):wchar_t(0xE70D),muted,8);}
   SelectObject(c->hdc,old);return CDRF_SKIPDEFAULT;}
  if(c->dwDrawStage==CDDS_POSTPAINT){RECT r{},last{};GetClientRect(header,&r);const int n=int(SendMessageW(header,HDM_GETITEMCOUNT,0,0));if(n>0&&SendMessageW(header,HDM_GETITEMRECT,n-1,reinterpret_cast<LPARAM>(&last)))r.left=last.right;if(r.right>r.left)paint(r);return CDRF_DODEFAULT;}}}
 // The theme draws its column lines down to the bottom. The part below the rows is painted here and taken out of what the list still has to paint,
 // so the lines never show, not even for a moment. While a selection is dragged (the list holds the mouse) the list paints all of it.
 if(m==WM_PAINT&&!a&&!highContrast&&GetCapture()!=w){RECT below=emptyBelowRows(w),dirty{};if(below.bottom>below.top&&GetUpdateRect(w,&dirty,FALSE)&&IntersectRect(&dirty,&dirty,&below)){
  if(HDC dc=GetDC(w)){HBRUSH back=CreateSolidBrush(white);FillRect(dc,&dirty,back);DeleteObject(back);ReleaseDC(w,dc);ValidateRect(w,&dirty);}}}
 if(m==WM_NCDESTROY)RemoveWindowSubclass(w,listProc,8);return DefSubclassProc(w,m,a,b);}
inline void polishList(HWND list){SetWindowSubclass(list,listProc,8,0);reportListColors(list);InvalidateRect(list,nullptr,TRUE);}
inline std::wstring comboItem(HWND combo,int index){
 const auto length=SendMessageW(combo,CB_GETLBTEXTLEN,index,0);
 if(length<=0)return {};
 std::wstring text(std::size_t(length)+1,L'\0');
 SendMessageW(combo,CB_GETLBTEXT,index,reinterpret_cast<LPARAM>(text.data()));
 text.resize(std::size_t(length));return text;
}
// Paint the native ComboLBox without changing its items, navigation, notifications or accessibility provider.
inline void paintComboList(HWND list,HWND combo,HDC dc){
 RECT client{};GetClientRect(list,&client);FillRect(dc,&client,paper);
 const auto chosen=INT_PTR(GetPropW(list,L"FixmereOpeningSelection"))-2;
 const auto focus=SendMessageW(list,LB_GETCARETINDEX,0,0);
 const auto count=SendMessageW(combo,CB_GETCOUNT,0,0);
 const auto saved=SaveDC(dc);
 SelectObject(dc,body);SetBkMode(dc,TRANSPARENT);
 for(auto i=SendMessageW(combo,CB_GETTOPINDEX,0,0);i>=0&&i<count;++i){
  RECT row{};if(SendMessageW(list,LB_GETITEMRECT,WPARAM(i),reinterpret_cast<LPARAM>(&row))==LB_ERR||row.top>=client.bottom)break;
  RECT tint=row;InflateRect(&tint,-d(3),-1);
  if(i==focus||i==chosen)roundRect(dc,tint,d(5),i==focus?tintAccent():tintSoft(),i==focus?hairline():CLR_NONE);
  if(i==chosen){
   RECT tick{row.left+d(7),row.top,row.left+d(25),row.bottom};
   glyph(dc,tick,0xE73E,accent,12);
  }
  RECT label=row;label.left+=d(30);label.right-=d(8);
  SetTextColor(dc,i==focus?accent:ink);
  const auto text=comboItem(combo,int(i));
  DrawTextW(dc,text.c_str(),-1,&label,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
 }
 RestoreDC(dc,saved);
}
inline constexpr UINT comboShowAll=WM_APP+15;
inline LRESULT CALLBACK comboListProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
 const auto combo=reinterpret_cast<HWND>(data);
 if(m==WM_NCDESTROY){RemovePropW(w,L"FixmereOpeningSelection");RemoveWindowSubclass(w,comboListProc,11);}
 if(m==comboShowAll){
  if(!highContrast&&IsWindowVisible(w)){
   RECT client{};GetClientRect(w,&client);
   const auto height=SendMessageW(combo,CB_GETITEMHEIGHT,0,0);
   const auto count=SendMessageW(combo,CB_GETCOUNT,0,0);
   if(height>0&&count>0&&count<=client.bottom/height)SendMessageW(combo,CB_SETTOPINDEX,0,0);
  }
  return 0;
 }
 if(!highContrast){
  if(m==WM_WINDOWPOSCHANGED&&(reinterpret_cast<WINDOWPOS*>(lp)->flags&SWP_SHOWWINDOW))
   PostMessageW(w,comboShowAll,0,0);
  if(m==WM_PAINT){PAINTSTRUCT ps{};auto dc=BeginPaint(w,&ps);paintComboList(w,combo,dc);EndPaint(w,&ps);return 0;}
  if(m==WM_ERASEBKGND)return 1;
  if(m==WM_PRINTCLIENT){paintComboList(w,combo,reinterpret_cast<HDC>(wp));return 0;}
  if(m==WM_NCPAINT){
   const auto result=DefSubclassProc(w,m,wp,lp);
   auto dc=GetWindowDC(w);if(!dc)return result;
   RECT bounds{};GetWindowRect(w,&bounds);OffsetRect(&bounds,-bounds.left,-bounds.top);
   auto edge=CreateSolidBrush(accent);FrameRect(dc,&bounds,edge);DeleteObject(edge);ReleaseDC(w,dc);
   return result;
  }
 }
 const auto result=DefSubclassProc(w,m,wp,lp);
 if(!highContrast&&(m==WM_MOUSEMOVE||m==WM_MOUSEWHEEL||m==WM_VSCROLL||m==LB_SETCARETINDEX||m==LB_SETCURSEL||m==WM_KEYDOWN))
  InvalidateRect(w,nullptr,FALSE);
 return result;
}
inline LRESULT CALLBACK comboProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
 if(highContrast&&(m==WM_PAINT||m==WM_ERASEBKGND))return DefSubclassProc(w,m,wp,lp);
 switch(m){
 case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT r{};GetClientRect(w,&r);HDC mem=CreateCompatibleDC(dc);HBITMAP bmp=CreateCompatibleBitmap(dc,r.right,r.bottom);auto oldBitmap=SelectObject(mem,bmp);
  HBRUSH back=CreateSolidBrush(surfaceBack(w));FillRect(mem,&r,back);DeleteObject(back);const bool on=IsWindowEnabled(w)!=FALSE,focus=GetFocus()==w;RECT box=r;InflateRect(&box,-1,-1);
  roundRect(mem,box,d(6),on?white:RGB(245,247,249),focus?accent:on?controlEdge():RGB(196,206,216),focus?1.6f:1.f);
  const auto t=comboItem(w,int(SendMessageW(w,CB_GETCURSEL,0,0)));
  auto oldFont=SelectObject(mem,(HFONT)SendMessageW(w,WM_GETFONT,0,0));SetBkMode(mem,TRANSPARENT);SetTextColor(mem,on?ink:muted);RECT text{r.left+d(10),r.top,r.right-d(30),r.bottom};DrawTextW(mem,t.c_str(),-1,&text,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);SelectObject(mem,oldFont);
  glyph(mem,RECT{r.right-d(30),r.top,r.right-d(8),r.bottom},0xE70D,on?muted:RGB(170,180,190),10);BitBlt(dc,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);SelectObject(mem,oldBitmap);DeleteObject(bmp);DeleteDC(mem);EndPaint(w,&ps);return 0;}
 case WM_ERASEBKGND:return 1;
 case WM_SETFOCUS:case WM_KILLFOCUS:case WM_ENABLE:case CB_SETCURSEL:{const LRESULT result=DefSubclassProc(w,m,wp,lp);InvalidateRect(w,nullptr,FALSE);return result;}
 case WM_KEYDOWN:case WM_CHAR:case WM_SYSKEYDOWN:{
  const auto result=DefSubclassProc(w,m,wp,lp);COMBOBOXINFO info{};info.cbSize=sizeof(info);
  if(SendMessageW(w,CB_GETDROPPEDSTATE,0,0)&&GetComboBoxInfo(w,&info))InvalidateRect(info.hwndList,nullptr,FALSE);
  return result;}
 case WM_NCDESTROY:RemoveWindowSubclass(w,comboProc,10);break;}
 return DefSubclassProc(w,m,wp,lp);}
inline LRESULT CALLBACK comboOwnerProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
 if(m==WM_COMMAND&&lp){
  const auto combo=reinterpret_cast<HWND>(lp);DWORD_PTR unused=0;
  const auto event=HIWORD(wp);
  if((event==CBN_DROPDOWN||event==CBN_CLOSEUP||event==CBN_SELCHANGE)&&GetWindowSubclass(combo,comboProc,10,&unused)){
   COMBOBOXINFO info{};info.cbSize=sizeof(info);
   if(GetComboBoxInfo(combo,&info)){
    if(event==CBN_DROPDOWN&&!highContrast){
     const auto count=SendMessageW(combo,CB_GETCOUNT,0,0);
     const auto stockWidth=SendMessageW(combo,CB_GETDROPPEDWIDTH,0,0);
     if(count>0&&stockWidth>0){
      auto dc=GetDC(combo);
      if(dc){
       auto font=SelectObject(dc,body);LONG longest=0;
       for(LRESULT i=0;i<count;++i){
        const auto text=comboItem(combo,int(i));SIZE size{};
        GetTextExtentPoint32W(dc,text.c_str(),int(text.size()),&size);longest=std::max(longest,size.cx);
       }
       SelectObject(dc,font);ReleaseDC(combo,dc);
       RECT work{};MONITORINFO screen{sizeof(screen)};if(GetMonitorInfoW(MonitorFromWindow(combo,MONITOR_DEFAULTTONEAREST),&screen))work=screen.rcWork;
       const auto needed=std::min<LONG>(longest+d(56),work.right>work.left?work.right-work.left:longest+d(56)); // a longer name ends in an ellipsis
       if(needed>stockWidth&&SendMessageW(combo,CB_SETDROPPEDWIDTH,WPARAM(needed),0)!=CB_ERR)
        SetPropW(info.hwndList,L"FixmereStockDropWidth",reinterpret_cast<HANDLE>(stockWidth));
      }
     }
     SetPropW(info.hwndList,L"FixmereOpeningSelection",reinterpret_cast<HANDLE>(SendMessageW(combo,CB_GETCURSEL,0,0)+2));
     if(count>0){
      const auto height=SendMessageW(combo,CB_GETITEMHEIGHT,0,0);
      if(height>0&&SendMessageW(combo,CB_SETITEMHEIGHT,0,d(28))!=CB_ERR)
       SetPropW(info.hwndList,L"FixmereStockRowHeight",reinterpret_cast<HANDLE>(height));
     }
    }else if(event==CBN_CLOSEUP){
     const auto width=RemovePropW(info.hwndList,L"FixmereStockDropWidth");
     if(width)SendMessageW(combo,CB_SETDROPPEDWIDTH,reinterpret_cast<WPARAM>(width),0);
     const auto height=GetPropW(info.hwndList,L"FixmereStockRowHeight");
     if(height)SendMessageW(combo,CB_SETITEMHEIGHT,0,reinterpret_cast<LPARAM>(height));
     RemovePropW(info.hwndList,L"FixmereStockRowHeight");
     RemovePropW(info.hwndList,L"FixmereOpeningSelection");
    }
    InvalidateRect(info.hwndList,nullptr,FALSE);InvalidateRect(combo,nullptr,FALSE);
   }
  }
 }
 if(m==WM_NCDESTROY)RemoveWindowSubclass(w,comboOwnerProc,12);
 return DefSubclassProc(w,m,wp,lp);
}
// WM_QUERYENDSESSION for a window whose work must not be cut off: Windows shows the reason and lets the person decide. Returns the message's answer.
inline LRESULT endSession(HWND w,bool busy,const wchar_t* why){if(busy)ShutdownBlockReasonCreate(w,why);else ShutdownBlockReasonDestroy(w);return !busy;}
inline void dropdown(HWND c){
 if((GetWindowLongW(c,GWL_STYLE)&CBS_DROPDOWNLIST)!=CBS_DROPDOWNLIST)return;
 COMBOBOXINFO info{};info.cbSize=sizeof(info);
 if(!GetComboBoxInfo(c,&info))return;
 if(SetWindowSubclass(c,comboProc,10,0)&&SetWindowSubclass(GetParent(c),comboOwnerProc,12,0))
  SetWindowSubclass(info.hwndList,comboListProc,11,reinterpret_cast<DWORD_PTR>(c));
}
// Read-only text boxes show their scroll bar only when the text does not fit.
inline void fitScroll(HWND e){RECT r{};GetClientRect(e,&r);HDC dc=GetDC(e);auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(e,WM_GETFONT,0,0)));TEXTMETRICW tm{};GetTextMetricsW(dc,&tm);SelectObject(dc,old);ReleaseDC(e,dc);ShowScrollBar(e,SB_VERT,LONG(SendMessageW(e,EM_GETLINECOUNT,0,0))*tm.tmHeight>r.bottom);}
// They are read-only, so Tab, Enter and Esc go to the window (next control, default button, close) instead of being trapped.
inline LRESULT CALLBACK scrollProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR,DWORD_PTR){const LRESULT result=DefSubclassProc(w,m,a,b);if(m==WM_GETDLGCODE)return result&~(DLGC_WANTALLKEYS|DLGC_WANTTAB);if((m==WM_SETTEXT||m==WM_SIZE||m==EM_REPLACESEL)&&!GetPropW(w,L"FixmereFitting")){SetPropW(w,L"FixmereFitting",(HANDLE)1);fitScroll(w);RemovePropW(w,L"FixmereFitting");}
 if(m==WM_NCDESTROY){RemovePropW(w,L"FixmereFitting");RemoveWindowSubclass(w,scrollProc,9);}return result;}
inline void autoScroll(HWND e){SetWindowSubclass(e,scrollProc,9,0);fitScroll(e);}
// Explorer theme: slim Windows 11 scroll bars, row hover and soft selection for lists, trees and text boxes.
inline void modern(HWND c){SetWindowTheme(c,L"Explorer",nullptr);}
inline LRESULT color(HDC dc,HWND control){SetBkMode(dc,TRANSPARENT);if(highContrast)SetBkColor(dc,GetSysColor(COLOR_WINDOW)); /* a closed combo box fills behind its text with this colour */
 auto role=(INT_PTR)GetPropW(control,L"FixmereTextRole");SetTextColor(dc,role==1?muted:role==2?accent:ink);if(GetPropW(control,L"FixmereField")&&!highContrast){SetBkColor(dc,white);return (LRESULT)paper;}if(GetPropW(GetParent(control),L"FixmereSurface"))return (LRESULT)(onCard(control)?paper:canvas);return (LRESULT)(GetPropW(control,L"FixmereCanvas")?canvas:paper);}
// Moves a child only when its rectangle changes, without copying its old pixels: a layout pass repaints only what moved.
// Immediate, not deferred: layouts read a child's size back straight after placing it.
inline void placePx(HWND c,int x,int y,int w,int h){w=std::max(w,1);h=std::max(h,1);RECT r{};GetWindowRect(c,&r);MapWindowPoints(nullptr,GetAncestor(c,GA_PARENT),reinterpret_cast<POINT*>(&r),2);if(r.left==x&&r.top==y&&r.right-r.left==w&&r.bottom-r.top==h)return;SetWindowPos(c,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);}
// For a ui::field the rect is the visible frame; the borderless edit sits inside it, vertically centred.
inline void place(HWND c,int x,int y,int w,int h){if(GetPropW(c,L"FixmereField")){RECT frameRect{d(x),d(y),d(x+std::max(w,1)),d(y+std::max(h,1))};HWND p=GetParent(c);auto repaint=[&](RECT r){InflateRect(&r,d(2),d(2));InvalidateRect(p,&r,FALSE);};
  auto f=std::find_if(fieldList().begin(),fieldList().end(),[c](const std::pair<HWND,RECT>&e){return e.first==c;});if(f==fieldList().end()){fieldList().push_back({c,frameRect});repaint(frameRect);}else if(!EqualRect(&f->second,&frameRect)){repaint(f->second);repaint(frameRect);f->second=frameRect;}
  int line=d(20);placePx(c,frameRect.left+d(9),frameRect.top+(frameRect.bottom-frameRect.top-line)/2,std::max(1,int(frameRect.right-frameRect.left)-d(18)),line);return;}placePx(c,d(x),d(y),d(std::max(w,1)),d(std::max(h,1)));}
// The list ends on a whole row or group header: when it must scroll, its height is trimmed to the bottom of the last element that fits, so nothing is cut in half.
inline void wholeRows(HWND list,int groups){RECT c{},r{};GetClientRect(list,&c);int bottom=0;bool cut=false;
 auto seen=[&](const RECT&e){if(e.bottom<=e.top)return;if(e.bottom<=c.bottom)bottom=std::max<int>(bottom,e.bottom);else if(e.top<c.bottom)cut=true;};
 for(int i=0,n=ListView_GetItemCount(list);i<n;++i)if(ListView_GetItemRect(list,i,&r,LVIR_BOUNDS))seen(r);
 for(int g=0;g<groups;++g){r={};if(ListView_GetGroupRect(list,g,LVGGR_HEADER,&r))seen(r);}
 const int slack=c.bottom-bottom;if(!cut||bottom<=0||slack<=0)return;
 RECT w{};GetWindowRect(list,&w);MapWindowPoints(nullptr,GetParent(list),reinterpret_cast<POINT*>(&w),2);placePx(list,w.left,w.top,w.right-w.left,w.bottom-w.top-slack);}
// Home-style group heading (accent glyph and section title) for an owner-drawn static.
inline void drawGroup(DRAWITEMSTRUCT*d,wchar_t glyph){ui::buffered(d,[glyph](DRAWITEMSTRUCT*q){RECT r=q->rcItem;HBRUSH b=CreateSolidBrush(ui::ground);FillRect(q->hDC,&r,b);DeleteObject(b);RECT g=r;g.right=g.left+ui::d(22);ui::glyph(q->hDC,g,glyph,ui::accent,16);wchar_t name[64]{};GetWindowTextW(q->hwndItem,name,64);RECT x=r;x.left=g.right+ui::d(6);
  auto old=SelectObject(q->hDC,ui::section);SetBkMode(q->hDC,TRANSPARENT);SetTextColor(q->hDC,ui::ink);DrawTextW(q->hDC,name,-1,&x,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(q->hDC,old);});}
// Last line of a layout pass: repaint the window ground (cards, field frames) and every child that moved before WM_SIZE
// returns, so a newly exposed strip is never left black (paintSurface swallows WM_ERASEBKGND).
inline void laidOut(HWND w){InvalidateRect(w,nullptr,FALSE);RedrawWindow(w,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);}
// WM_SETTINGCHANGE is broadcast for many unrelated things (environment, taskbar, policy); only these change how we draw.
inline bool settingsChanged(WPARAM wp,LPARAM lp){const auto s=reinterpret_cast<const wchar_t*>(lp);return wp==SPI_SETHIGHCONTRAST||wp==SPI_SETNONCLIENTMETRICS||wp==SPI_SETCLIENTAREAANIMATION||(s&&(!lstrcmpW(s,L"ImmersiveColorSet")||!lstrcmpW(s,L"WindowsThemeElement")));}
inline void secondary(HWND c){SetPropW(c,L"FixmereTextRole",(HANDLE)1);}
inline progress_card::Style progressStyle(){progress_card::Style s;s.dpi=dpi;s.title=section;s.body=body;s.caption=captionFont;s.strong=strong;s.back=white;s.ink=ink;s.muted=muted;s.highContrast=highContrast;s.round=[](HDC dc,RECT r,int radius,COLORREF fill,COLORREF edge){roundRect(dc,r,radius,fill,edge);};return s;}
inline bool workArea(HWND w,RECT& work){MONITORINFO info{sizeof(info)};if(GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&info)){work=info.rcWork;return true;}return SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0)!=FALSE;}
inline RECT fitWindowBounds(RECT wanted,const RECT& work){const LONG width=std::max(1L,std::min(wanted.right-wanted.left,work.right-work.left)),height=std::max(1L,std::min(wanted.bottom-wanted.top,work.bottom-work.top));const LONG x=std::max(work.left,std::min(wanted.left,work.right-width)),y=std::max(work.top,std::min(wanted.top,work.bottom-height));return {x,y,x+width,y+height};}
inline void initialSize(HWND w,int width,int height,UINT localDpi){RECT work{};if(!workArea(w,work))return;const int margin=MulDiv(20,static_cast<int>(localDpi),96),ww=std::max(1,std::min(MulDiv(width,static_cast<int>(localDpi),96),static_cast<int>(work.right-work.left)-margin)),hh=std::max(1,std::min(MulDiv(height,static_cast<int>(localDpi),96),static_cast<int>(work.bottom-work.top)-margin));SetWindowPos(w,nullptr,work.left+(work.right-work.left-ww)/2,work.top+(work.bottom-work.top-hh)/2,ww,hh,SWP_NOZORDER|SWP_NOACTIVATE);}
inline void initialSize(HWND w,int width,int height){initialSize(w,width,height,dpi);}
// WM_GETMINMAXINFO minimum, no larger than the work area: a fixed minimum taller than a small or 200% screen
// would push the window's bottom buttons under the taskbar.
inline POINT minimumTrack(HWND w,int width,int height){RECT work{};if(!workArea(w,work))return {d(width),d(height)};
 return {std::min<LONG>(d(width),work.right-work.left),std::min<LONG>(d(height),work.bottom-work.top)};}
// ---- shared screen helpers (one copy for every screen) ----
// Test seam: a fixture assigns its own function here instead of showing real dialogs.
inline HRESULT (WINAPI*taskDialog)(const TASKDIALOGCONFIG*,int*,int*,BOOL*)=TaskDialogIndirect;
// A ring (anti-aliased through GDI+ when it is there): the track, then `share` of it from the top, clockwise.
inline void ring(HDC dc,RECT box,double share,COLORREF track,COLORREF fill,float width,float start=-90.f){auto&g=gdip();void*gr=nullptr;if(!g.ok||g.FromHDC(dc,&gr)!=0)return;g.Smoothing(gr,4);
 const float x=box.left+width/2,y=box.top+width/2,w=float(box.right-box.left)-width,h=float(box.bottom-box.top)-width;
 const auto arc=[&](float start,float sweep,COLORREF c){void*path=nullptr;void*pen=nullptr;g.CreatePath(0,&path);g.AddArc(path,x,y,w,h,start,sweep);g.Pen(argb(c),width,2,&pen);g.DrawPath(gr,pen,path);g.DeletePen(pen);g.DeletePath(path);};
 arc(0,360,track);if(share>0)arc(start,float(360*std::min(share,1.0)),fill);g.DeleteGraphics(gr);}
// Shows a prepared TaskDialog and returns the pressed button; IDCANCEL when the dialog could not be shown.
inline int askConfig(const TASKDIALOGCONFIG& c){int pressed=IDCANCEL;return SUCCEEDED(taskDialog(&c,&pressed,nullptr,nullptr))?pressed:IDCANCEL;}
// Question with one action button and a safe Cancel: Cancel is the default and Esc. `yes` is {id,text}; `no` is the Cancel caption; `expanded` (optional) is the details text.
// Returns yes.nButtonID or IDCANCEL. Pass the window as `owner` and the tool name as `caption` ("Fixmere Repair").
inline int ask(HWND owner,const wchar_t*caption,const wchar_t*instruction,const wchar_t*content,const std::wstring&expanded,TASKDIALOG_BUTTON yes,const wchar_t*no){TASKDIALOG_BUTTON buttons[]={yes,{IDCANCEL,no}};
 TASKDIALOGCONFIG c{};c.cbSize=sizeof(c);c.hwndParent=owner;c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_SIZE_TO_CONTENT;c.pszWindowTitle=caption;c.pszMainIcon=TD_WARNING_ICON;c.pszMainInstruction=instruction;c.pszContent=content;
 if(!expanded.empty())c.pszExpandedInformation=expanded.c_str();c.cButtons=2;c.pButtons=buttons;c.nDefaultButton=IDCANCEL;return askConfig(c);}
// Save report without a usable report folder: ask before the report replaces what is on the clipboard.
inline bool offerCopy(HWND owner,const wchar_t*caption,bool noFolder){return ask(owner,caption,noFolder?L"No report folder is set":L"The report could not be saved",L"Copy the report instead? It replaces what is on the clipboard now. Preferences sets the report folder.",L"",{200,L"Copy report"},L"Cancel")==200;}
// One-button notice (OK is the default and Esc closes it). `icon` is a TD_*_ICON; `content` may be empty.
inline int notify(HWND owner,const wchar_t*caption,const wchar_t*instruction,const wchar_t*content,PCWSTR icon){TASKDIALOGCONFIG c{};c.cbSize=sizeof(c);c.hwndParent=owner;c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_SIZE_TO_CONTENT;c.dwCommonButtons=TDCBF_OK_BUTTON;c.nDefaultButton=IDOK;c.pszWindowTitle=caption;c.pszMainIcon=icon;c.pszMainInstruction=instruction;if(content&&*content)c.pszContent=content;return askConfig(c);}
// Width in pixels of `s` in `f`, measured on window `w` (call after ui::init so fonts are scaled).
inline int textPx(HWND w,HFONT f,const wchar_t*s){HDC dc=GetDC(w);if(!dc)return 0;HGDIOBJ old=SelectObject(dc,f);SIZE z{};GetTextExtentPoint32W(dc,s,int(wcslen(s)),&z);SelectObject(dc,old);ReleaseDC(w,dc);return z.cx;}
// Pixels a list column needs: its header (semibold) or its widest cell, plus padding. `w` is any window of the screen.
inline int fitColumn(HWND w,const wchar_t*head,std::initializer_list<const wchar_t*> cells){int n=textPx(w,strong,head);for(auto c:cells)n=std::max(n,textPx(w,body,c));return n+d(14);}
// Columns as wide as their content or header; the first gives way so nothing scrolls sideways; the last takes the rest.
// Call after the list has its final size and items.
inline void fitColumns(HWND list){
 const int n=Header_GetItemCount(ListView_GetHeader(list));if(n<2)return;RECT rc{};GetClientRect(list,&rc);int used=0;
 const HWND header=ListView_GetHeader(list);
 int tail=d(60);{wchar_t t[64]{};HDITEMW h{};h.mask=HDI_TEXT;h.pszText=t;h.cchTextMax=64;if(SendMessageW(header,HDM_GETITEMW,n-1,reinterpret_cast<LPARAM>(&h)))tail=textPx(list,strong,t)+d(22);} // the last column gives way to the header first, so names stay readable
 for(int c=0;c<n-1;++c){ListView_SetColumnWidth(list,c,LVSCW_AUTOSIZE_USEHEADER);wchar_t t[64]{};HDITEMW h{};h.mask=HDI_TEXT;h.pszText=t;h.cchTextMax=64;SendMessageW(header,HDM_GETITEMW,c,reinterpret_cast<LPARAM>(&h));
  const int w=(std::max)(ListView_GetColumnWidth(list,c),textPx(list,strong,t)+d(22)); // the header is painted semibold, wider than Windows measures it
  ListView_SetColumnWidth(list,c,w);used+=w;}
 if(used+tail>rc.right){const int first=ListView_GetColumnWidth(list,0),fitted=(std::min)(first,(std::max)(d(160),first-(used+tail-int(rc.right))));ListView_SetColumnWidth(list,0,fitted);used-=first-fitted;}
 ListView_SetColumnWidth(list,n-1,(std::max)(tail,int(rc.right)-used));
}
// DIP a button needs for its caption plus padding (the unit ui::place takes).
inline int fitButton(HWND b){wchar_t t[64]{};GetWindowTextW(b,t,64);return MulDiv(textPx(b,body,t)+d(28)+(GetPropW(b,L"FixmereGlyph")?d(26):0),96,int(dpi));}
// DIP a one-line label needs for its own text and font, so a heading is never cut by a fixed width.
inline int labelWidth(HWND c){wchar_t t[128]{};GetWindowTextW(c,t,128);return MulDiv(textPx(c,reinterpret_cast<HFONT>(SendMessageW(c,WM_GETFONT,0,0)),t),96,int(dpi))+4;}
// A status line beside the footer buttons: one or two wrapped lines, centred on the box the layout gives it.
inline LRESULT CALLBACK centredProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR){
 if(m==WM_NCDESTROY)RemoveWindowSubclass(w,centredProc,id);
 if(m==WM_SETTEXT){const auto done=DefSubclassProc(w,m,a,b);InvalidateRect(w,nullptr,FALSE);return done;}
 if(m!=WM_PAINT&&m!=WM_PRINTCLIENT)return DefSubclassProc(w,m,a,b);
 PAINTSTRUCT p{};HDC dc=m==WM_PAINT?BeginPaint(w,&p):reinterpret_cast<HDC>(a);
 RECT r{};GetClientRect(w,&r);std::wstring s(size_t(GetWindowTextLengthW(w)),L'\0');if(!s.empty())GetWindowTextW(w,s.data(),int(s.size()+1));
 const auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(w,WM_GETFONT,0,0)));
 FillRect(dc,&r,reinterpret_cast<HBRUSH>(SendMessageW(GetParent(w),WM_CTLCOLORSTATIC,reinterpret_cast<WPARAM>(dc),reinterpret_cast<LPARAM>(w))));
 RECT need=r;DrawTextW(dc,s.c_str(),-1,&need,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
 r.top+=(std::max)(0L,(r.bottom-need.bottom)/2);DrawTextW(dc,s.c_str(),-1,&r,DT_WORDBREAK|DT_NOPREFIX);
 SelectObject(dc,old);if(m==WM_PAINT)EndPaint(w,&p);return 0;}
inline void centred(HWND c){SetWindowSubclass(c,centredProc,13,0);}
// Width of a list's vertical scrollbar for the window's own DPI (Per-Monitor v2), not the system DPI.
inline int scrollbarWidth(HWND w){static const auto forDpi=reinterpret_cast<int(WINAPI*)(int,UINT)>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"GetSystemMetricsForDpi"));return forDpi?forDpi(SM_CXVSCROLL,windowDpi(w)):GetSystemMetrics(SM_CXVSCROLL);}
// Static text drawn straight on the window canvas (no own background); `extra` adds STATIC styles such as SS_ENDELLIPSIS.
inline HWND canvasText(HWND parent,const wchar_t*value,int id,HFONT font=nullptr,DWORD extra=0){HWND c=text(parent,value,id,font,extra);SetPropW(c,L"FixmereCanvas",(HANDLE)1);return c;}
}

