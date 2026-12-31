#pragma once
// The choice window: a question with a few big answers, drawn as cards in the house style. One press chooses and closes, or ticks when several may be chosen (ChoiceLook::action).
// The caller builds the same TASKDIALOGCONFIG as for Windows' own dialog and may add what that one cannot show (ChoiceLook).
// Windows' dialog is still used when a test replaced ui::taskDialog, before ui::init, and when this window cannot be made.
#include "ui_radio.hpp"
#include <functional>
namespace ui {
// Extras for the button with this id. `about` replaces the button's own lines under its title.
struct ChoiceCard {int id=0;wchar_t glyph=0;std::wstring tag,about,path,state,value,note;int level=1;bool enabled=true;}; // level: tone of state, as in ui::tone
struct ChoiceLook {std::vector<ChoiceCard> cards;std::wstring about,foot;double share=-1;std::wstring done,left;std::function<std::wstring(const std::vector<int>&)> action;std::vector<int>* picked=nullptr;}; // about replaces the content; share 0..1 draws the bar with its two captions; with action a click ticks a card instead of choosing it, the text it returns for the ticked ids names the button that ends with IDOK, picked gets the ids, and the tick box means all
namespace choice {
inline constexpr int Cancel=IDCANCEL,Tick=9101,Heading=9102,About=9103,Bar=9104,Go=9105,First=9200;inline constexpr UINT Relayout=WM_APP+41;inline constexpr UINT_PTR Wheel=1;
struct Item {HWND w=nullptr;ChoiceCard card;std::wstring title;bool on=false;};
struct State {const TASKDIALOGCONFIG* c=nullptr;const ChoiceLook* look=nullptr;std::vector<Item> items;HWND window=nullptr,view=nullptr,heading=nullptr,about=nullptr,bar=nullptr,tick=nullptr,go=nullptr,cancel=nullptr,focus=nullptr;
 int result=IDCANCEL,scroll=0,target=0,range=0,valueWidth=0;bool done=false,ticked=false,laying=false,icons=false;};
inline const wchar_t* str(PCWSTR s){return s&&!IS_INTRESOURCE(s)?s:L"";}
inline State* of(HWND w){return reinterpret_cast<State*>(GetWindowLongPtrW(w,GWLP_USERDATA));}
// Draws one block of wrapped text, or only measures it; returns its height.
inline int block(HDC dc,HFONT f,COLORREF colour,const std::wstring& s,RECT r,bool draw,bool right=false){if(s.empty())return 0;const auto old=SelectObject(dc,f);RECT need=r;const UINT how=DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX|(right?DT_RIGHT:DT_LEFT);
 DrawTextW(dc,s.c_str(),-1,&need,how|DT_CALCRECT);const int h=need.bottom-need.top;if(draw){r.bottom=r.top+h;SetTextColor(dc,colour);DrawTextW(dc,s.c_str(),-1,&r,how);}SelectObject(dc,old);return h;}
inline int width(HDC dc,HFONT f,const std::wstring& s){SIZE z{};const auto old=SelectObject(dc,f);GetTextExtentPoint32W(dc,s.c_str(),int(s.size()),&z);SelectObject(dc,old);return z.cx;}
// The inside of a card, used for its height and for painting, so the two always agree.
inline int content(HDC dc,const State& s,const Item& i,RECT r,bool draw){const auto& c=i.card;const COLORREF main=c.enabled?ink:highContrast?GetSysColor(COLOR_GRAYTEXT):muted,quiet=c.enabled?muted:main;
 InflateRect(&r,-d(14),-d(12));const int top=r.top;SetBkMode(dc,TRANSPARENT);
 if(s.icons){if(draw&&c.glyph){const RECT box{r.left,top,r.left+d(36),top+d(36)};roundRect(dc,box,d(8),i.on?accent:tintAccent(),highContrast?hairline():CLR_NONE);ui::glyph(dc,box,i.on?wchar_t(0xE73E):c.glyph,i.on?white:c.enabled?accent:main,20);}r.left+=d(50);}
 int side=0;if(!c.value.empty()){RECT v{r.right-s.valueWidth,top,r.right,r.bottom};side=block(dc,strong,main,c.value,v,draw,true);v.top+=side;side+=block(dc,captionFont,quiet,c.note,v,draw,true);r.right-=s.valueWidth+d(14);}
 r.right=std::max(r.right,r.left+d(60));const int titleHeight=block(dc,section,main,i.title,r,draw);int y=top+titleHeight;
 if(!c.tag.empty()){const int at=r.left+width(dc,section,i.title)+d(8),need=width(dc,captionFont,c.tag)+d(22);const bool beside=at+need<=r.right;const RECT t=beside?RECT{at,top,r.right,top+titleHeight}:RECT{r.left,y+d(2),r.right,y+d(24)};if(draw)chip(dc,t,c.tag,0,true);if(!beside)y+=d(26);}
 const auto line=[&](HFONT f,COLORREF colour,const std::wstring& text,int gap){if(text.empty())return;y+=gap;y+=block(dc,f,colour,text,RECT{r.left,y,r.right,r.bottom},draw);};
 line(body,quiet,c.about,d(1));line(captionFont,quiet,c.path,d(3));
 COLORREF tint,strongColor;tone(c.level,tint,strongColor);line(captionFont,strongColor,c.state,d(4));
 return std::max({y-top,side,s.icons?d(36):0})+2*d(12);}
inline void drawCard(const State& s,const Item& i,DRAWITEMSTRUCT* p){buffered(p,[&](DRAWITEMSTRUCT* q){const HBRUSH back=CreateSolidBrush(surfaceBack(q->hwndItem));FillRect(q->hDC,&q->rcItem,back);DeleteObject(back);
  const bool on=i.card.enabled,focus=GetFocus()==q->hwndItem,pressed=(q->itemState&ODS_SELECTED)!=0,hot=on&&GetPropW(q->hwndItem,L"FixmereHover");
  const COLORREF fill=highContrast?white:!on?tintSoft():pressed?RGB(214,230,245):hot||i.on?tintAccent():white;RECT edge=q->rcItem;if(focus)InflateRect(&edge,-d(1),-d(1)); /* the thick outline stays inside the button */roundRect(q->hDC,edge,d(8),fill,on&&(focus||hot||i.on)?accent:on?controlEdge():hairline(),focus?float(d(2)):1.f);content(q->hDC,s,i,q->rcItem,true);});}
inline void drawBar(const State& s,DRAWITEMSTRUCT* p){buffered(p,[&](DRAWITEMSTRUCT* q){RECT r=q->rcItem;const HBRUSH back=CreateSolidBrush(surfaceBack(q->hwndItem));FillRect(q->hDC,&r,back);DeleteObject(back);
  RECT track{r.left,r.top,r.right,r.top+d(6)};roundRect(q->hDC,track,d(3),highContrast?white:hairline(),highContrast?ink:CLR_NONE);COLORREF tint,strongColor;tone(1,tint,strongColor);
  RECT part=track;part.right=part.left+LONG(std::lround((track.right-track.left)*std::clamp(s.look->share,0.,1.)));if(part.right-part.left>=d(2))roundRect(q->hDC,part,d(3),strongColor,CLR_NONE);
  r.top=track.bottom+d(5);SetBkMode(q->hDC,TRANSPARENT);block(q->hDC,captionFont,muted,s.look->done,r,true);block(q->hDC,captionFont,muted,s.look->left,r,true,true);});}
inline void scrollTo(State& s,int to){to=std::clamp(to,0,s.range);if(to==s.scroll)return;const int by=to-s.scroll;s.scroll=to;SCROLLINFO i{sizeof(i),SIF_POS};i.nPos=to;SetScrollInfo(s.view,SB_VERT,&i,TRUE);scrollBy(s.view,by);}
// Brings a card that got the focus fully into view.
inline void reveal(State& s,HWND w){RECT r=inParent(w),c{};GetClientRect(s.view,&c);const int gap=d(12);int to=s.scroll;if(r.bottom+gap>c.bottom)to+=r.bottom+gap-c.bottom;if(r.top-gap<to-s.scroll)to=s.scroll+r.top-gap;s.target=std::clamp(to,0,s.range);scrollTo(s,s.target);}
// Places everything for a client width; returns the height the view needs. The fonts can have been made again since the last pass.
inline int place(State& s,int w){HDC dc=GetDC(s.view);const int m=d(20),logo=d(44);int y=d(16)-s.scroll;const auto font=[](HWND c,HFONT f){SendMessageW(c,WM_SETFONT,WPARAM(f),FALSE);};font(s.heading,section);font(s.about,body);
 const auto move=[](HWND c,int x,int top,int width,int height){SetWindowPos(c,nullptr,x,top,width,height,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);};
 const int x=m+logo+d(14),room=std::max(d(80),w-x-m);const RECT all{0,0,room,0};const std::wstring head=str(s.c->pszMainInstruction),about=s.look->about.empty()?str(s.c->pszContent):s.look->about;
 const int h1=block(dc,section,ink,head,all,false),h2=block(dc,body,ink,about,all,false),text=h1+(h2?d(3)+h2:0),top=y+std::max(0,(logo-text)/2);
 move(GetDlgItem(s.view,9000),m,y,logo,logo);move(s.heading,x,top,room,h1);move(s.about,x,top+h1+d(3),room,h2);y+=std::max(logo,text)+d(16);
 if(s.bar){const int h=d(11)+block(dc,captionFont,ink,L"0",all,false);move(s.bar,m,y,w-2*m,h);y+=h+d(14);}
 s.valueWidth=0;for(auto& i:s.items)s.valueWidth=std::max({s.valueWidth,width(dc,strong,i.card.value),width(dc,captionFont,i.card.note)});s.valueWidth=std::min(s.valueWidth,(w-2*m)*2/5);
 for(auto& i:s.items){const RECT r{0,0,w-2*m,0};const int h=content(dc,s,i,r,false);move(i.w,m,y,w-2*m,h);y+=h+d(10);}
 ReleaseDC(s.view,dc);return y+s.scroll+d(8);}
// What the button at the bottom takes from the foot line's width.
inline int goWidth(const State& s){return s.go?d(200)+d(10):0;}
inline std::vector<int> chosen(const State& s){std::vector<int> ids;for(const auto& i:s.items)if(i.on)ids.push_back(i.card.id);return ids;}
inline void announce(const State& s,const Item& i){std::wstring name=i.title;for(const auto* part:{&i.card.tag,&i.card.about,&i.card.path,&i.card.value,&i.card.note,&i.card.state})if(!part->empty())name+=L". "+*part;if(s.go)name+=i.on?L". Selected":L". Not selected";named(i.w,name.c_str());}
// The button, the tick box and the cards follow the ticked cards.
inline void refresh(State& s){const auto ids=chosen(s);size_t can=0;for(const auto& i:s.items)can+=i.card.enabled;SetWindowTextW(s.go,s.look->action(ids).c_str());EnableWindow(s.go,!ids.empty());InvalidateRect(s.go,nullptr,FALSE);if(s.tick)SendMessageW(s.tick,BM_SETCHECK,can&&ids.size()==can?BST_CHECKED:BST_UNCHECKED,0);}
inline void turn(State& s,Item& i,bool on){if(!i.card.enabled||i.on==on)return;i.on=on;announce(s,i);NotifyWinEvent(EVENT_OBJECT_NAMECHANGE,i.w,OBJID_CLIENT,CHILDID_SELF);InvalidateRect(i.w,nullptr,FALSE);}
inline int footer(const State& s,int w){HDC dc=GetDC(s.window);int h=d(60);if(!s.look->foot.empty())h=std::max(h,block(dc,captionFont,ink,s.look->foot,RECT{0,0,std::max(d(80),w-d(20)*3-d(100)-goWidth(s)),0},false)+d(24));if(s.tick)h+=d(38);ReleaseDC(s.window,dc);return h;}
inline void layout(State& s){if(s.laying||!s.view)return;s.laying=true;RECT c{};GetClientRect(s.window,&c);const int foot=footer(s,c.right),m=d(20);
 SetWindowPos(s.view,nullptr,0,0,c.right,std::max<int>(1,c.bottom-foot),SWP_NOZORDER|SWP_NOACTIVATE);
 ShowScrollBar(s.view,SB_VERT,FALSE); /* measured without it, or its own width can wrap a line and make it needed */
 for(int pass=0;pass<2;++pass){RECT v{};GetClientRect(s.view,&v);const int need=place(s,v.right);s.range=std::max<int>(0,need-v.bottom);if(s.scroll>s.range){s.scroll=s.target=s.range;place(s,v.right);}
  SCROLLINFO i{sizeof(i),SIF_RANGE|SIF_PAGE|SIF_POS};i.nMax=need-1;i.nPage=UINT(v.bottom);i.nPos=s.scroll;SetScrollInfo(s.view,SB_VERT,&i,TRUE);RECT after{};GetClientRect(s.view,&after);if(after.right==v.right)break;} // a scroll bar that came or went changes the width
 actionBar(s.window,MulDiv(c.bottom-foot,96,int(dpi)));int y=c.bottom-foot;
 if(s.tick){SendMessageW(s.tick,WM_SETFONT,WPARAM(body),FALSE);SetWindowPos(s.tick,nullptr,m,y+d(8),c.right-2*m,d(30),SWP_NOZORDER|SWP_NOACTIVATE);}
 SendMessageW(s.cancel,WM_SETFONT,WPARAM(body),FALSE);SetWindowPos(s.cancel,nullptr,c.right-m-d(100),c.bottom-d(48),d(100),d(36),SWP_NOZORDER|SWP_NOACTIVATE);
 if(s.go){SendMessageW(s.go,WM_SETFONT,WPARAM(body),FALSE);SetWindowPos(s.go,nullptr,c.right-m-d(100)-goWidth(s),c.bottom-d(48),d(200),d(36),SWP_NOZORDER|SWP_NOACTIVATE);}
 if(const HWND note=GetDlgItem(s.window,About)){SendMessageW(note,WM_SETFONT,WPARAM(captionFont),FALSE);const int w=std::max<int>(d(80),c.right-3*m-d(100)-goWidth(s));HDC dc=GetDC(note);const int h=block(dc,captionFont,ink,s.look->foot,RECT{0,0,w,0},false);ReleaseDC(note,dc);SetWindowPos(note,nullptr,m,c.bottom-d(30)-h/2,w,h,SWP_NOZORDER|SWP_NOACTIVATE);}
 s.laying=false;RedrawWindow(s.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);}
inline void finish(State& s,int result){if(s.done)return;s.result=result;s.ticked=s.tick&&SendMessageW(s.tick,BM_GETCHECK,0,0)==BST_CHECKED;s.done=true;}
// The window and the scrolling view inside it share one procedure.
inline LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b){
 if(m==WM_NCCREATE)SetWindowLongPtrW(w,GWLP_USERDATA,LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams));
 auto* const s=of(w);if(!s)return DefWindowProcW(w,m,a,b);if(LRESULT painted=0;paintSurface(w,m,painted))return painted;
 switch(m){
 case WM_SIZE:if(w==s->window)layout(*s);return 0;
 case WM_CTLCOLORSTATIC:return color(reinterpret_cast<HDC>(a),reinterpret_cast<HWND>(b));
 case WM_DRAWITEM:{auto* p=reinterpret_cast<DRAWITEMSTRUCT*>(b);if(p->hwndItem==s->bar){drawBar(*s,p);return TRUE;}for(auto& i:s->items)if(i.w==p->hwndItem){drawCard(*s,i,p);return TRUE;}if(drawButton(b))return TRUE;break;}
 case WM_NOTIFY:if(LRESULT drawn=0;customDraw(b,drawn))return drawn;break;
 case WM_COMMAND:{const HWND from=reinterpret_cast<HWND>(b);if(HIWORD(a)==BN_SETFOCUS||HIWORD(a)==BN_KILLFOCUS){for(auto& i:s->items)if(i.w==from){if(HIWORD(a)==BN_SETFOCUS)reveal(*s,from);InvalidateRect(from,nullptr,FALSE);}return 0;}
  if(HIWORD(a)!=BN_CLICKED)return 0;for(auto& i:s->items)if(from&&i.w==from){if(s->go){turn(*s,i,!i.on);refresh(*s);}else if(i.card.enabled)finish(*s,i.card.id);return 0;}
  if(s->go&&from==s->tick){const bool all=SendMessageW(from,BM_GETCHECK,0,0)==BST_CHECKED;for(auto& i:s->items)turn(*s,i,all);refresh(*s);return 0;}
  if(s->go&&from==s->go){if(s->look->picked)*s->look->picked=chosen(*s);finish(*s,IDOK);return 0;}if(LOWORD(a)==Cancel)finish(*s,IDCANCEL);return 0;}
 case WM_MOUSEWHEEL:{if(!s->range)return 0;UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);const int by=GET_WHEEL_DELTA_WPARAM(a),step=MulDiv(-by,lines==WHEEL_PAGESCROLL?d(240):int(lines)*d(24),WHEEL_DELTA);s->target=std::clamp(s->target+step,0,s->range);
  if(!glideOn()||by%WHEEL_DELTA)scrollTo(*s,s->target);else SetTimer(s->view,Wheel,10,nullptr);return 0;}
 case WM_TIMER:if(a==Wheel){scrollTo(*s,glideStep(s->scroll,s->target));if(s->scroll==s->target)KillTimer(w,Wheel);return 0;}break;
 case WM_VSCROLL:{SCROLLINFO i{sizeof(i),SIF_ALL};GetScrollInfo(s->view,SB_VERT,&i);int to=s->scroll;switch(LOWORD(a)){case SB_LINEUP:to-=d(24);break;case SB_LINEDOWN:to+=d(24);break;case SB_PAGEUP:to-=int(i.nPage);break;case SB_PAGEDOWN:to+=int(i.nPage);break;case SB_THUMBTRACK:case SB_THUMBPOSITION:to=i.nTrackPos;break;case SB_TOP:to=0;break;case SB_BOTTOM:to=s->range;break;default:return 0;}
  s->target=std::clamp(to,0,s->range);scrollTo(*s,s->target);return 0;}
 case WM_ACTIVATE:if(w==s->window){if(LOWORD(a)==WA_INACTIVE){const HWND f=GetFocus();if(f&&IsChild(w,f))s->focus=f;}else if(s->focus)SetFocus(s->focus);return 0;}break;
 case WM_SETTINGCHANGE:case WM_THEMECHANGED:case WM_DPICHANGED:if(w==s->window)PostMessageW(w,Relayout,0,0);return 0; // the owner makes the fonts and colours again; this window follows after it
 case Relayout:frame(w);surface(w);surface(s->view);layout(*s);return 0;
 case WM_CLOSE:finish(*s,IDCANCEL);return 0;
 case WM_DESTROY:clearCards(w);actionBar(w,-1);s->done=true;if(w==s->window)s->window=nullptr;else s->view=nullptr;return 0;}
 return DefWindowProcW(w,m,a,b);}
inline bool build(State& s,HWND owner){const auto instance=GetModuleHandleW(nullptr);WNDCLASSW k{};k.hInstance=instance;k.lpfnWndProc=proc;k.lpszClassName=L"FixmereChoice";k.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));k.hIcon=reinterpret_cast<HICON>(owner?GetClassLongPtrW(owner,GCLP_HICON):0);if(!RegisterClassW(&k)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return false;
 const auto& c=*s.c;s.window=CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_CONTROLPARENT,k.lpszClassName,str(c.pszWindowTitle),WS_POPUP|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,0,0,d(560),d(400),owner,nullptr,instance,&s);if(!s.window)return false;
 s.view=CreateWindowExW(WS_EX_CONTROLPARENT,k.lpszClassName,L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|WS_CLIPCHILDREN,0,0,1,1,s.window,nullptr,instance,&s);if(!s.view)return false;
 for(HWND w:{s.window,s.view})surface(w);frame(s.window);composite(s.view,true);
 symbol(s.view,brandId,9000,44);s.heading=canvasText(s.view,str(c.pszMainInstruction),Heading,section);s.about=canvasText(s.view,s.look->about.empty()?str(c.pszContent):s.look->about.c_str(),About);secondary(s.about);
 if(s.look->share>=0){s.bar=CreateWindowExW(0,L"STATIC",(s.look->done+L", "+s.look->left).c_str(),WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,s.view,HMENU(INT_PTR(Bar)),instance,nullptr);if(!s.bar)return false;}
 for(UINT n=0;n<c.cButtons;++n){Item i;const std::wstring label=str(c.pButtons[n].pszButtonText);const auto cut=label.find(L'\n');i.title=label.substr(0,cut);for(auto& x:s.look->cards)if(x.id==c.pButtons[n].nButtonID)i.card=x;i.card.id=c.pButtons[n].nButtonID;
  if(i.card.about.empty()&&cut!=label.npos)i.card.about=label.substr(cut+1);s.icons|=i.card.glyph!=0;i.w=button(s.view,i.title.c_str(),First+int(n));if(!i.w)return false;if(!n)SetWindowLongPtrW(i.w,GWL_STYLE,GetWindowLongPtrW(i.w,GWL_STYLE)|WS_GROUP);if(!i.card.enabled)EnableWindow(i.w,FALSE);
  announce(s,i);s.items.push_back(std::move(i));}
 if(const auto text=str(c.pszVerificationText);*text){s.tick=CreateWindowExW(0,L"BUTTON",text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_GROUP|BS_AUTOCHECKBOX|BS_NOTIFY,0,0,1,1,s.window,HMENU(INT_PTR(Tick)),instance,nullptr);if(!s.tick)return false;toggle(s.tick);if(c.dwFlags&TDF_VERIFICATION_FLAG_CHECKED)SendMessageW(s.tick,BM_SETCHECK,BST_CHECKED,0);}
 if(!s.look->foot.empty())secondary(canvasText(s.window,s.look->foot.c_str(),About,captionFont));
 if(s.look->action){s.go=button(s.window,L"",Go,true);if(!s.go)return false;SetWindowLongPtrW(s.go,GWL_STYLE,GetWindowLongPtrW(s.go,GWL_STYLE)|WS_GROUP);for(auto& i:s.items)announce(s,i);refresh(s);}
 s.cancel=button(s.window,L"Cancel",Cancel);if(!s.cancel)return false;SetWindowLongPtrW(s.cancel,GWL_STYLE,GetWindowLongPtrW(s.cancel,GWL_STYLE)|WS_GROUP);
 RECT work{};if(!workArea(owner,work))return false;const int w=std::min<int>(d(560),work.right-work.left-d(16));RECT size{0,0,w,0};
 const auto adjust=reinterpret_cast<BOOL(WINAPI*)(RECT*,DWORD,BOOL,DWORD,UINT)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"AdjustWindowRectExForDpi")));const DWORD style=DWORD(GetWindowLongPtrW(s.window,GWL_STYLE)),ex=DWORD(GetWindowLongPtrW(s.window,GWL_EXSTYLE));
 s.laying=true;size.bottom=place(s,w)+footer(s,w);s.laying=false;if(adjust)adjust(&size,style,FALSE,ex,windowDpi(owner));else AdjustWindowRectEx(&size,style,FALSE,ex);
 RECT o{};GetWindowRect(owner,&o);const int W=size.right-size.left,H=size.bottom-size.top,x=(o.left+o.right-W)/2,y=(o.top+o.bottom-H)/2;const RECT at=fitWindowBounds(RECT{x,y,x+W,y+H},work);
 SetWindowPos(s.window,nullptr,at.left,at.top,at.right-at.left,at.bottom-at.top,SWP_NOZORDER|SWP_NOACTIVATE);layout(s);
 s.focus=s.cancel;for(auto& i:s.items)if(i.card.id==c.nDefaultButton&&i.card.enabled)s.focus=i.w;return true;}
}
// Shows the question and returns the pressed button's id; IDCANCEL for Cancel, Esc and X, `failed` when it could not be shown. ticked receives the tick box.
inline int askChoice(const TASKDIALOGCONFIG& c,const ChoiceLook& look={},BOOL* ticked=nullptr,int failed=IDCANCEL){
 const HWND owner=c.hwndParent?GetAncestor(c.hwndParent,GA_ROOT):nullptr;const auto windows=[&]{int pressed=IDCANCEL;BOOL tick=FALSE;if(FAILED(taskDialog(&c,&pressed,nullptr,&tick)))return failed;if(ticked)*ticked=tick;return pressed;};
 if(taskDialog!=TaskDialogIndirect||!owner||!body||!c.cButtons)return windows();
 choice::State s;s.c=&c;s.look=&look;const HWND was=GetFocus();
 if(!choice::build(s,owner)){if(s.window)DestroyWindow(s.window);return windows();}
 const bool wasEnabled=!EnableWindow(owner,FALSE);ShowWindow(s.window,SW_SHOW);SetFocus(s.focus);
 MSG m{};bool quit=false;while(!s.done){if(GetMessageW(&m,nullptr,0,0)<=0){quit=true;break;}if(!s.window||!IsDialogMessageW(s.window,&m)){TranslateMessage(&m);DispatchMessageW(&m);}}
 if(wasEnabled&&IsWindow(owner))EnableWindow(owner,TRUE); /* before the window goes, or Windows activates another program */if(s.window)DestroyWindow(s.window);if(IsWindow(was)&&IsWindowEnabled(was))SetFocus(was);
 if(quit)PostQuitMessage(int(m.wParam));if(ticked)*ticked=s.ticked;return quit?IDCANCEL:s.result;}
}
