#pragma once
// One choice out of a few, drawn as owner-drawn buttons: one tab stop, the arrow keys move the choice, screen readers hear radio buttons.
// Only for choices that do nothing until another button starts the work: moving through them chooses each one.
#include "native_ui.hpp"
namespace ui {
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
