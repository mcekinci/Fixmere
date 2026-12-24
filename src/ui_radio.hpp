#pragma once
// One choice out of a few, drawn as owner-drawn buttons: one tab stop, the arrow keys move the choice, screen readers hear radio buttons.
// Only for choices that do nothing until another button starts the work: moving through them chooses each one.
#include "native_ui.hpp"
#include <oleacc.h>
namespace ui {
// PROPID_ACC_ROLE, _STATE, _DESCRIPTION and _NAME of oleacc.h, which no import library holds.
inline constexpr GUID accRole{0xcb905ff2,0x7bd1,0x4c05,{0xb3,0xc8,0xe6,0xc2,0x41,0x36,0x4d,0x70}},accState{0xa8d4d5b0,0x0a21,0x42d0,{0xa5,0xc0,0x51,0x4e,0x98,0x4f,0x45,0x7b}},accDescription{0x4d48dfe4,0xbd3f,0x491f,{0xa6,0x48,0x49,0x2d,0x6f,0x20,0xc5,0x88}},accName{0x608d3df8,0x8128,0x4aa7,{0xa4,0x28,0xf5,0x5e,0x49,0x26,0x72,0x91}};
inline IAccPropServices* accProps(){static IAccPropServices* const p=[]{IAccPropServices* made=nullptr;const auto make=[&]{return CoCreateInstance(__uuidof(CAccPropServices),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&made));};
  if(make()==CO_E_NOTINITIALIZED&&SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE)))make();return made;}();return p;}
inline LRESULT CALLBACK namedProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR){if(m==WM_NCDESTROY){if(auto p=accProps())p->ClearHwndProps(w,DWORD(OBJID_CLIENT),CHILDID_SELF,&accName,1);RemoveWindowSubclass(w,namedProc,id);}return DefSubclassProc(w,m,a,b);}
// The name screen readers say for a list or field. Without one, Windows takes the text of whatever control comes before it.
inline void named(HWND w,const wchar_t* name){if(auto p=accProps())if(SUCCEEDED(p->SetHwndPropStr(w,DWORD(OBJID_CLIENT),CHILDID_SELF,accName,name)))SetWindowSubclass(w,namedProc,32,0);}
inline void radioState(HWND w){VARIANT v{};v.vt=VT_I4;v.lVal=STATE_SYSTEM_FOCUSABLE|(GetPropW(w,L"FixmereSelected")?STATE_SYSTEM_CHECKED:0)|(GetFocus()==w?STATE_SYSTEM_FOCUSED:0)|(IsWindowEnabled(w)?0:STATE_SYSTEM_UNAVAILABLE);
 if(auto p=accProps())if(SUCCEEDED(p->SetHwndProp(w,DWORD(OBJID_CLIENT),CHILDID_SELF,accState,v)))NotifyWinEvent(EVENT_OBJECT_STATECHANGE,w,OBJID_CLIENT,CHILDID_SELF);}
inline LRESULT CALLBACK radioProc(HWND w,UINT m,WPARAM a,LPARAM b,UINT_PTR id,DWORD_PTR group){
 if(m==WM_GETDLGCODE)return DefSubclassProc(w,m,a,b)|DLGC_WANTARROWS;
 if(m==WM_KEYDOWN&&(a==VK_LEFT||a==VK_UP||a==VK_RIGHT||a==VK_DOWN)){
  const auto all=reinterpret_cast<HWND*>(group);const int n=int(INT_PTR(GetPropW(w,L"FixmereRadios"))),step=a==VK_LEFT||a==VK_UP?n-1:1;int at=0;while(at<n&&all[at]!=w)++at;
  for(int i=0;i<n;++i){at=(at+step)%n;if(all[at]!=w&&IsWindowEnabled(all[at])){SendMessageW(w,WM_CHANGEUISTATE,MAKEWPARAM(UIS_CLEAR,UISF_HIDEFOCUS),0);SetFocus(all[at]);SendMessageW(GetParent(w),WM_COMMAND,MAKEWPARAM(GetDlgCtrlID(all[at]),BN_CLICKED),LPARAM(all[at]));break;}}
  return 0;}
 if(m==WM_NCDESTROY){RemovePropW(w,L"FixmereRadios");if(auto p=accProps()){const MSAAPROPID set[]={accRole,accState,accDescription};p->ClearHwndProps(w,DWORD(OBJID_CLIENT),CHILDID_SELF,set,3);}RemoveWindowSubclass(w,radioProc,id);}
 const auto done=DefSubclassProc(w,m,a,b);if(m==WM_SETFOCUS||m==WM_KILLFOCUS||m==WM_ENABLE)radioState(w);return done;}
// Marks group[chosen] and makes it the tab stop. Call after every change of the choice; group must outlive its buttons. what names the group for screen readers.
inline void radios(HWND* group,int n,int chosen,const wchar_t* what){
 choose(group,n,chosen);
 for(int i=0;i<n;++i){const HWND w=group[i];if(!w)continue;const LONG_PTR style=GetWindowLongPtrW(w,GWL_STYLE),want=i==chosen?style|WS_TABSTOP:style&~LONG_PTR(WS_TABSTOP);const bool made=!GetPropW(w,L"FixmereRadios");
  if(made){SetPropW(w,L"FixmereRadios",HANDLE(INT_PTR(n)));SetWindowSubclass(w,radioProc,31,DWORD_PTR(group));
   if(auto p=accProps()){VARIANT role{};role.vt=VT_I4;role.lVal=ROLE_SYSTEM_RADIOBUTTON;p->SetHwndProp(w,DWORD(OBJID_CLIENT),CHILDID_SELF,accRole,role);p->SetHwndPropStr(w,DWORD(OBJID_CLIENT),CHILDID_SELF,accDescription,what);}}
  if(made||want!=style){SetWindowLongPtrW(w,GWL_STYLE,want);radioState(w);}}}
}
