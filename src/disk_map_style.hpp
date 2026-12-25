#pragma once
// One look for a partition block, shared by the imaging, clone and Partitions pages: a light tint of its type colour, a thin edge, the used part a little stronger.
// Edge and width mark the chosen block.
#include "native_ui.hpp"
namespace disk_map {
inline COLORREF kindColor(const std::wstring&k){if(ui::highContrast)return ui::accent;return k==L"EFI"?RGB(214,140,40):k==L"MSR"?RGB(140,150,160):k==L"Recovery"?RGB(40,140,120):k==L"Other"||k==L"Linux"?RGB(120,90,170):ui::accent;}
inline COLORREF mix(COLORREF c,double keep){return RGB(int(GetRValue(c)*keep+255*(1-keep)),int(GetGValue(c)*keep+255*(1-keep)),int(GetBValue(c)*keep+255*(1-keep)));}
inline void part(HDC dc,const RECT& b,COLORREF hue,COLORREF edge=CLR_NONE,int width=1){ui::roundRect(dc,b,ui::d(5),ui::highContrast?GetSysColor(COLOR_WINDOW):mix(hue,0.10),edge!=CLR_NONE?edge:ui::highContrast?ui::ink:mix(hue,0.35),float(width));}
inline void space(HDC dc,const RECT& b,COLORREF back,COLORREF edge=CLR_NONE,int width=1){ui::roundRect(dc,b,ui::d(5),ui::highContrast?GetSysColor(COLOR_WINDOW):back,edge!=CLR_NONE?edge:ui::highContrast?ui::ink:ui::hairline(),float(width));}
inline void used(HDC dc,const RECT& b,COLORREF hue,double share){RECT r=b;InflateRect(&r,-1,-1);r.right=r.left+LONG(double(r.right-r.left)*std::min(1.0,share));if(r.right-r.left>=ui::d(4))ui::roundRect(dc,r,ui::d(4),ui::highContrast?GetSysColor(COLOR_BTNFACE):mix(hue,0.28),CLR_NONE);}
}
