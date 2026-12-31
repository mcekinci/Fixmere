#define UNICODE
#define _UNICODE
#define FIXMERE_MOTION_TEST // the tests move the clock, so a busy PC cannot fail them
#include "../src/native_ui.hpp"
#include "../FixmereFiles/src/ui_theme.hpp"
#include <cstdio>
// The motion of the chosen tab and of switches, in a real window that is shown off-screen.
static LRESULT CALLBACK motionProc(HWND w,UINT m,WPARAM a,LPARAM b){LRESULT r=0;if(ui::paintSurface(w,m,r))return r;if(m==WM_DRAWITEM)return ui::drawButton(b);if(m==WM_NOTIFY&&ui::customDraw(b,r))return r;return DefWindowProcW(w,m,a,b);}
static void pump(DWORD ms){for(const auto end=GetTickCount64()+ms;GetTickCount64()<end;Sleep(5)){MSG m;while(GetTickCount64()<end&&PeekMessageW(&m,nullptr,0,0,PM_REMOVE))DispatchMessageW(&m);}} // a frame outlasts the glide timer, so the queue may never run empty
static bool pictured=true;
static std::vector<DWORD> picture(HWND w){RECT r{};GetClientRect(w,&r);std::vector<DWORD> px(size_t(r.right)*r.bottom);BITMAPINFO i{};i.bmiHeader={sizeof(BITMAPINFOHEADER),r.right,-r.bottom,1,32,BI_RGB};HDC dc=CreateCompatibleDC(nullptr);void* bits=nullptr;HBITMAP bmp=CreateDIBSection(dc,&i,DIB_RGB_COLORS,&bits,nullptr,0);auto old=SelectObject(dc,bmp);
 pictured=PrintWindow(w,dc,PW_CLIENTONLY)&&pictured;GdiFlush();memcpy(px.data(),bits,px.size()*4);SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);return px;}
template<class Check> static void motionTests(Check check){
 WNDCLASSW c{};c.lpfnWndProc=motionProc;c.lpszClassName=L"FixmereMotionTest";c.hInstance=GetModuleHandleW(nullptr);RegisterClassW(&c);
 HWND w=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,c.lpszClassName,L"",WS_POPUP|WS_CLIPCHILDREN,-4000,-4000,500,200,nullptr,nullptr,c.hInstance,nullptr);ui::highContrast=false;ui::surface(w);
 HWND row[3],other[2];for(int i=0;i<3;++i){row[i]=ui::button(w,L"Tab",10+i);MoveWindow(row[i],10+i*110,10,100,34,FALSE);}for(int i=0;i<2;++i){other[i]=ui::button(w,L"View",20+i);MoveWindow(other[i],10+i*110,60,100,34,FALSE);}
 HWND sw=CreateWindowW(L"BUTTON",L"Switch",WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX,10,110,200,30,w,nullptr,c.hInstance,nullptr);SendMessageW(sw,WM_SETFONT,(WPARAM)ui::body,0);ui::toggle(sw);
 auto& g=ui::glide();auto show=[&]{RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);};auto near2=[](LONG a,LONG b){return std::abs(a-b)<=2;};
 auto settle=[&]{for(int i=0;i<200&&(g.target||(ui::slideOf(sw)->moving));++i){ui::motionClock+=50;pump(20);}show();};
 ui::motionClock=1000;ui::choose(row,3,0);ui::choose(other,2,0);ShowWindow(w,SW_SHOWNOACTIVATE);show();check(!g.target,"the first choice does not move");
 {const auto px=picture(w);check((px[size_t(16)*500+60]&0xFFFFFF)==0xEAF3FB&&(px[size_t(16)*500+300]&0xFFFFFF)==0xFFFFFF,"the pictures show the chosen tab");}
 if(!ui::motionOn()){std::puts("Motion is off here: Windows animations are off, or this is Windows PE");ui::choose(row,3,2);check(!g.target,"motion off: the tab changes at once");SendMessageW(sw,BM_SETCHECK,1,0);show();check(!ui::slideOf(sw)->moving&&ui::slideNow(*ui::slideOf(sw))==1,"motion off: the switch changes at once");DestroyWindow(w);return;}
 ui::choose(row,3,2);check(g.target==row[2]&&ui::glideNow().left==10,"the pill starts at the old tab");
 g.start=ui::motionMs()-80;const LONG mid=ui::glideNow().left;check(mid>20&&mid<230,"the pill is between the tabs");
 g.from={60,10,160,44};g.to={60,10,160,44};g.start=ui::motionMs();show();check((picture(w)[size_t(27)*500+115]&0xFFFFFF)==0xEAF3FB,"a repaint keeps the pill in the gap between two tabs");g.from={10,10,110,44};g.to={230,10,330,44};g.start=ui::motionMs()-80;
 ui::choose(row,3,1);check(g.target==row[1]&&near2(g.from.left,mid)&&g.to.left==120,"a new choice continues from where the pill is");
 ui::choose(other,2,1);check(g.target==other[1]&&!ui::gliding(row[1])&&g.from.left==10,"another row ends the first glide");
 settle();check(!g.target,"the glide ends");const auto moved=picture(w);ui::choose(row,3,1);show();check(moved==picture(w),"after the glide the window looks as it does at rest");
 for(bool hover:{false,true}){ui::choose(row,3,0);settle();if(hover)SetPropW(row[2],L"FixmereHover",(HANDLE)1);ui::choose(row,3,2);g.start=ui::motionMs()-ui::GlideMs;show();const auto last=picture(w);const bool still=g.target==row[2];ui::glideEnd();show();const auto rest=picture(w);int most=0;for(size_t i=0;i<rest.size();++i)for(int k=0;k<24;k+=8)most=std::max(most,std::abs(int(rest[i]>>k&255)-int(last[i]>>k&255)));check(still&&most<=8, /* only corner pixels blend a shade differently */hover?"the glide lands on the look under the pointer":"the last step looks as at rest");}
 RemovePropW(row[2],L"FixmereHover");ui::choose(row,3,1);settle();
 // A glide that something interrupts: the window is at rest at once, and nothing of the pill stays.
 auto interrupted=[&](const char* name,auto change,auto back){ui::choose(row,3,0);settle();ui::choose(row,3,2);g.start=ui::motionMs()-80;ui::glideFrame();change();show();const bool dead=!ui::gliding(row[0])&&!ui::glideParent();const auto now=picture(w);settle();const bool ended=!g.target;check(dead&&ended&&now==picture(w),name);back();show();};
 interrupted("a moved row ends the glide",[&]{for(int i=0;i<3;++i)MoveWindow(row[i],20+i*110,14,100,34,TRUE);},[&]{for(int i=0;i<3;++i)MoveWindow(row[i],10+i*110,10,100,34,TRUE);});
 interrupted("a hidden row ends the glide",[&]{for(HWND t:row)ShowWindow(t,SW_HIDE);},[&]{for(HWND t:row)ShowWindow(t,SW_SHOWNA);});
 interrupted("a disabled tab ends the glide",[&]{EnableWindow(row[2],FALSE);},[&]{EnableWindow(row[2],TRUE);});
 interrupted("high contrast ends the glide",[&]{ui::highContrast=true;},[&]{ui::highContrast=false;});
 ui::choose(row,3,1);ui::choose(row,3,2);check(g.target==row[2],"two choices before a paint still glide");settle();ui::choose(row,3,1);settle();
 ui::choose(row,3,-1);check(!g.target,"no choice, no glide");ui::choose(row,3,0);check(!g.target,"a first choice in a row does not glide");
 RemovePropW(row[0],L"FixmereGlides");ui::highContrast=true;show();ui::highContrast=false;ui::choose(row,3,1);check(!g.target,"a row its tool paints itself does not glide");show();
 MoveWindow(row[2],230,60,100,34,FALSE);ui::choose(row,3,2);check(!g.target,"tabs on different lines do not glide");show();
 ui::highContrast=true;ui::choose(other,2,0);check(!g.target,"no glide in high contrast");ui::highContrast=false;show();
 ui::choose(other,2,1);DestroyWindow(other[1]);check(!g.target&&g.row.empty(),"a destroyed tab ends the glide");
 auto* s=ui::slideOf(sw);check(s&&!s->moving&&s->was==0,"a switch does not move on its first paint");const auto off=picture(w);
 auto set=[&](bool on){SendMessageW(sw,BM_SETCHECK,on,0);RedrawWindow(sw,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);};
 set(true);check(s->moving&&ui::slideNow(*s)<.05,"a switch starts from its old side");
 s->start=ui::motionMs()-50;const double at=ui::slideNow(*s);set(false);check(s->moving&&at>.2&&at<1&&std::abs(ui::slideNow(*s)-at)<.1,"a quick second press does not make the knob jump");
 settle();check(!s->moving&&picture(w)==off,"the switch ends exactly where it began");
 set(true);s->start=ui::motionMs()-50;ui::highContrast=true;show();check(!s->moving&&ui::slideNow(*s)==1,"high contrast ends a slide on its way");set(false);check(!s->moving,"no slide in high contrast");ui::highContrast=false;set(true);settle();
 ShowWindow(w,SW_HIDE);SendMessageW(sw,BM_SETCHECK,0,0);ShowWindow(w,SW_SHOWNOACTIVATE);show();check(!s->moving&&s->was==0,"a switch changed while hidden is shown at rest");
 check(pictured,"every picture was taken");DestroyWindow(w);}
template<class Check> static void fieldTests(Check check){
 HWND w=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"FixmereMotionTest",L"",WS_POPUP,-4000,-4000,400,100,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);ui::surface(w);
 HWND e=CreateWindowW(L"EDIT",L"Words",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,0,0,1,1,w,nullptr,nullptr,nullptr);ui::field(e);ShowWindow(w,SW_SHOWNOACTIVATE);ui::place(e,10,10,200,34);
 auto press=[&](int x,int y){SendMessageW(e,EM_SETSEL,2,2);SendMessageW(w,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(ui::d(x),ui::d(y)));const bool took=GetCapture()==e;SendMessageW(e,WM_LBUTTONUP,0,0);DWORD at=99;SendMessageW(e,EM_GETSEL,(WPARAM)&at,0);return took?int(at):-1;};
 check(press(12,12)==0,"a press in a field's left padding puts the caret at the start");check(press(206,40)==5,"a press in its right padding puts the caret at the end");check(press(300,20)==-1,"a press outside the field does nothing");
 EnableWindow(e,FALSE);check(press(12,12)==-1,"a disabled field ignores a press in its padding");DestroyWindow(w);}
int main(){int failures=0;auto check=[&](bool ok,const char* name){std::printf("%s %s\n",ok?"PASS":"FAIL",name);failures+=!ok;};
 UiColors colors;check(ColorRef(colors.accentHot)==RGB(15,69,114)&&ColorRef(colors.buttonDown)==RGB(222,230,238)&&ColorRef(colors.danger)==RGB(176,40,40),"Suite and Files button state palette");
 HWND parent=CreateWindowW(L"STATIC",L"",WS_OVERLAPPED,0,0,320,120,nullptr,nullptr,nullptr,nullptr);ui::init(parent);ui::highContrast=true;
 HWND button=ui::button(parent,L"Navigation",1);SetPropW(button,L"FixmereNav",(HANDLE)1);
 HDC dc=CreateCompatibleDC(nullptr);HBITMAP bitmap=CreateBitmap(320,100,1,32,nullptr);auto old=SelectObject(dc,bitmap);DRAWITEMSTRUCT draw{};draw.CtlType=ODT_BUTTON;draw.hwndItem=button;draw.hDC=dc;draw.rcItem={0,0,320,40};
 for(bool selected:{false,true})for(bool disabled:{false,true})for(bool focus:{false,true}){if(selected)SetPropW(button,L"FixmerePrimary",(HANDLE)1);else RemovePropW(button,L"FixmerePrimary");draw.itemState=(disabled?ODS_DISABLED:0)|(focus?ODS_FOCUS:0);ui::drawButton((LPARAM)&draw);check(GetTextColor(dc)==GetSysColor(selected?COLOR_HIGHLIGHTTEXT:disabled?COLOR_GRAYTEXT:COLOR_WINDOWTEXT),"navigation uses OS text pairs");}
 DestroyWindow(button);button=CreateWindowW(L"BUTTON",L"Toggle",WS_CHILD|BS_AUTOCHECKBOX,0,0,320,40,parent,nullptr,nullptr,nullptr);SendMessageW(button,WM_SETFONT,(WPARAM)ui::body,0);ui::toggle(button);for(bool disabled:{false,true})for(bool on:{false,true})for(bool focus:{false,true}){EnableWindow(button,!disabled);SendMessageW(button,BM_SETCHECK,on?BST_CHECKED:BST_UNCHECKED,0);NMCUSTOMDRAW cd{};cd.hdr.hwndFrom=button;cd.hdr.code=NM_CUSTOMDRAW;cd.dwDrawStage=CDDS_PREPAINT;cd.hdc=dc;cd.uItemState=focus?CDIS_FOCUS:0;LRESULT result=0;ui::customDraw((LPARAM)&cd,result);check(GetTextColor(dc)==GetSysColor(disabled?COLOR_GRAYTEXT:COLOR_WINDOWTEXT),"toggle uses OS text pair");check(GetPixel(dc,on?27:11,20)==GetSysColor(on?COLOR_HIGHLIGHTTEXT:disabled?COLOR_GRAYTEXT:COLOR_WINDOWTEXT),"toggle knob uses OS track pair");}
 for(unsigned dpi:{96u,144u,192u}){HFONT owner=UiMakeFont(UiRole::Section,dpi);HFONT percent=progress_card::percentFont(MulDiv(40,dpi,96),owner);auto prior=SelectObject(dc,percent);SIZE size{};GetTextExtentPoint32W(dc,L"100%",4,&size);check(size.cx<=MulDiv(110,dpi,96)&&size.cy<=MulDiv(56,dpi,96),"100 percent fits at each DPI");SelectObject(dc,prior);DeleteObject(owner);}
 motionTests(check);fieldTests(check);
 SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);DestroyWindow(parent);ui::cleanup();return failures?1:0;
}
