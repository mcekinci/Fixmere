#pragma once
// Transfer history: every copy and move since Fixmere Files was started, newest first. The chosen one opens and shows
// what failed, why, and what can be done about it.
#include "../../src/native_ui.hpp"
#include <functional>
#include <string>
#include <vector>
namespace transfer_history {
struct Failed { std::wstring path,reason; };
struct Row {
    unsigned id=0; int tone=progress_card::Good; bool moving=false,repeatable=false,retry=false;
    std::wstring title,result,when,size,time,speed,source,destination,log; // title: "Photos \u2192 E:\\Backup"; time: how long it took
    std::vector<Failed> failures; unsigned failed=0;                       // failures holds at most the first of them
};
enum class Do { Nothing,Retry,Repeat,Source,Destination };
struct State {
    std::vector<Row> rows; std::function<std::vector<Row>()> load; std::function<bool()> busy; // busy: a transfer runs, so nothing new can start
    std::function<unsigned()> revision;                                                       // changes when a transfer has finished
    std::function<void(HWND,const std::wstring&)> viewLog,saveLog;
    Do action=Do::Nothing; unsigned id=0; bool done=false,wasBusy=false; unsigned seen=0;
    HWND window=nullptr,head=nullptr,page=nullptr,close=nullptr,empty=nullptr,failures=nullptr,actions[6]={}; std::vector<HWND> lines; int chosen=0,scroll=0,target=0,content=0;
};
enum { LineId=300,RetryId=400,RepeatId,DestinationId,SourceId,ViewLogId,SaveLogId,FailuresId=420,HeadId,EmptyId };
inline void words(HDC dc,const std::wstring& text,RECT r,HFONT font,COLORREF ink,UINT how=DT_LEFT) {
    auto old=SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,ink); DrawTextW(dc,text.c_str(),-1,&r,how|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS); SelectObject(dc,old);
}
inline std::wstring spoken(const Row& r) { std::wstring s=(r.moving?L"Move, ":L"Copy, ")+r.title+L". "+r.result+L". "+r.when; for (const auto* part:{&r.size,&r.time,&r.speed}) if (!part->empty()) s+=L", "+*part; return s; }
inline void drawLine(const DRAWITEMSTRUCT* q,const Row& row,bool chosen) {
    HDC dc=q->hDC; const RECT r=q->rcItem; HBRUSH back=CreateSolidBrush(ui::surfaceBack(q->hwndItem)); FillRect(dc,&r,back); DeleteObject(back);
    const bool hot=GetPropW(q->hwndItem,L"FixmereHover")!=nullptr; if (hot && !ui::highContrast) ui::roundRect(dc,r,ui::d(6),ui::tintSoft(),CLR_NONE);
    COLORREF tint,strong; ui::tone(row.tone,tint,strong); const int size=ui::d(36),mid=(r.top+r.bottom)/2; const RECT icon={r.left+ui::d(10),mid-size/2,r.left+ui::d(10)+size,mid-size/2+size};
    ui::roundRect(dc,icon,size/2,tint,ui::highContrast?strong:CLR_NONE); ui::glyph(dc,icon,ui::toneGlyph(row.tone),strong,16);
    const int width=MulDiv(r.right-r.left,96,int(ui::dpi)); const bool wide=width>=700; int right=r.right-ui::d(30);
    const auto column=[&](int w,const std::wstring& value,const wchar_t* name) { const RECT box={right-ui::d(w),r.top,right,r.bottom}; right=box.left-ui::d(8);
        words(dc,value.empty()?L"-":value,{box.left,mid-ui::d(20),box.right,mid},ui::body,ui::ink,DT_RIGHT); words(dc,name,{box.left,mid,box.right,mid+ui::d(19)},ui::captionFont,ui::muted,DT_RIGHT); };
    column(92,row.speed,L"average speed"); if (wide) column(80,row.time,L"time"); column(80,row.size,row.moving?L"moved":L"copied");
    const int x=icon.right+ui::d(12); words(dc,row.title,{x,mid-ui::d(21),right,mid},ui::strong,ui::ink);
    { auto old=SelectObject(dc,ui::captionFont); SIZE s={}; GetTextExtentPoint32W(dc,row.result.c_str(),int(row.result.size()),&s); SelectObject(dc,old); const int end=std::min<int>(x+s.cx+ui::d(2),right);
      words(dc,row.result,{x,mid,end,mid+ui::d(19)},ui::captionFont,strong); if (end+ui::d(40)<right) words(dc,L"\u00b7  "+row.when,{end+ui::d(8),mid,right,mid+ui::d(19)},ui::captionFont,ui::muted); }
    ui::glyph(dc,{r.right-ui::d(26),r.top,r.right-ui::d(6),r.bottom},chosen?0xE70E:0xE70D,ui::muted,10);
    if ((q->itemState&ODS_FOCUS) && !(q->itemState&ODS_NOFOCUSRECT)) { RECT focus=r; InflateRect(&focus,-ui::d(2),-ui::d(2)); DrawFocusRect(dc,&focus); }
}
inline void drawFailures(const DRAWITEMSTRUCT* q,const Row& row) {
    HDC dc=q->hDC; const RECT r=q->rcItem; HBRUSH back=CreateSolidBrush(ui::surfaceBack(q->hwndItem)); FillRect(dc,&r,back); DeleteObject(back);
    COLORREF tint,strong; ui::tone(progress_card::Bad,tint,strong); ui::roundRect(dc,r,ui::d(6),tint,ui::highContrast?strong:CLR_NONE);
    int y=r.top+ui::d(6); const int middle=r.left+(r.right-r.left)*11/20;
    for (const auto& f:row.failures) { auto old=SelectObject(dc,ui::body); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,ui::ink); RECT path={r.left+ui::d(12),y,middle,y+ui::d(22)}; DrawTextW(dc,f.path.c_str(),-1,&path,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_PATH_ELLIPSIS|DT_END_ELLIPSIS); SelectObject(dc,old);
        words(dc,f.reason,{middle+ui::d(12),y,r.right-ui::d(12),y+ui::d(22)},ui::captionFont,strong); y+=ui::d(22); }
    if (row.failed>row.failures.size()) words(dc,L"and "+std::to_wstring(row.failed-row.failures.size())+L" more. The log names every one.",{r.left+ui::d(12),y,r.right-ui::d(12),y+ui::d(22)},ui::captionFont,ui::muted);
}
inline constexpr int LineH=62,Gap=8;
inline void place(State& s) {
    RECT r={}; GetClientRect(s.page,&r); const int width=MulDiv(r.right,96,int(ui::dpi)),view=MulDiv(r.bottom,96,int(ui::dpi)); int total=0;
    for (int pass=0;pass<2;++pass) {
        int y=pass?-s.scroll:0; if (pass) ui::clearCards(s.page);
        for (int i=0;i<int(s.rows.size());++i) {
            const Row& row=s.rows[size_t(i)]; const bool open=i==s.chosen; const int shown=int(row.failures.size())+(row.failed>row.failures.size()?1:0);
            // The action buttons wrap when the page is narrow.
            int per=0,extra=0; if (open) { per=std::max(1,std::min(6,(width-24+6)/(126+6))); extra=(shown?shown*22+12+8:0)+((6+per-1)/per)*38+6; }
            if (pass) { ui::card(s.page,0,y,width,LineH+extra); ui::place(s.lines[size_t(i)],2,y+2,width-4,LineH-4);
                if (open) { int at=y+LineH; if (shown) { ui::place(s.failures,12,at,width-24,shown*22+12); at+=shown*22+20; } ShowWindow(s.failures,shown?SW_SHOWNA:SW_HIDE);
                    for (int b=0;b<6;++b) ui::place(s.actions[b],12+(b%per)*132,at+(b/per)*38,126,32); } }
            y+=LineH+extra+Gap; if (!pass) total=y;
        }
        if (!pass) { s.content=std::max(0,total-Gap); s.scroll=std::clamp(s.scroll,0,std::max(0,s.content-view)); }
    }
    SCROLLINFO bar={sizeof(bar),SIF_RANGE|SIF_PAGE|SIF_POS,0,std::max(0,s.content-1),UINT(view),s.scroll,0}; SetScrollInfo(s.page,SB_VERT,&bar,TRUE); InvalidateRect(s.page,nullptr,FALSE);
}
inline void scrollTo(State& s,int to) {
    RECT r={}; GetClientRect(s.page,&r); to=std::clamp(to,0,std::max(0,s.content-MulDiv(r.bottom,96,int(ui::dpi)))); if (to==s.scroll) return;
    const int from=s.scroll; s.scroll=to; ui::scrollPage(s.page,from,to); SCROLLINFO bar={sizeof(bar),SIF_POS,0,0,0,to,0}; SetScrollInfo(s.page,SB_VERT,&bar,TRUE);
}
inline void reveal(State& s,HWND child) { // the control that got the focus is fully visible
    RECT c={},p={}; GetWindowRect(child,&c); MapWindowPoints(nullptr,s.page,reinterpret_cast<POINT*>(&c),2); GetClientRect(s.page,&p);
    const int top=MulDiv(c.top,96,int(ui::dpi)),bottom=MulDiv(c.bottom,96,int(ui::dpi)),view=MulDiv(p.bottom,96,int(ui::dpi));
    if (top<0) scrollTo(s,s.scroll+top-4); else if (bottom>view) scrollTo(s,s.scroll+bottom-view+6);
}
inline void enable(State& s) {
    const bool any=!s.rows.empty(),idle=!(s.busy && s.busy()); const Row none; const Row& r=any?s.rows[size_t(s.chosen)]:none; s.wasBusy=!idle;
    const bool on[6]={idle && r.retry,idle && r.repeatable,!r.destination.empty(),!r.source.empty(),!r.log.empty(),!r.log.empty()};
    for (int i=0;i<6;++i) { ShowWindow(s.actions[i],any?SW_SHOWNA:SW_HIDE); EnableWindow(s.actions[i],on[i]); }
}
inline void choose(State& s,int row) {
    if (s.rows.empty()) return; s.chosen=std::clamp(row,0,int(s.rows.size())-1);
    for (int i=0;i<int(s.lines.size());++i) { const LONG_PTR style=GetWindowLongPtrW(s.lines[size_t(i)],GWL_STYLE); SetWindowLongPtrW(s.lines[size_t(i)],GWL_STYLE,i==s.chosen?style|WS_TABSTOP:style&~LONG_PTR(WS_TABSTOP)); }
    // The opened transfer's buttons follow it in the Tab order.
    HWND after=s.lines[size_t(s.chosen)]; for (HWND c:{s.failures,s.actions[0],s.actions[1],s.actions[2],s.actions[3],s.actions[4],s.actions[5]}) { SetWindowPos(c,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); after=c; }
    std::wstring failed; for (const auto& f:s.rows[size_t(s.chosen)].failures) failed+=f.path+L": "+f.reason+L". "; SetWindowTextW(s.failures,failed.c_str());
    enable(s); place(s);
}
inline void fill(State& s) {
    const unsigned keep=s.rows.empty()?0:s.rows[size_t(s.chosen)].id; for (HWND c:s.lines) DestroyWindow(c); s.lines.clear(); if (s.load) s.rows=s.load(); if (s.revision) s.seen=s.revision();
    for (int i=0;i<int(s.rows.size());++i) { HWND c=ui::button(s.page,spoken(s.rows[size_t(i)]).c_str(),LineId+i); s.lines.push_back(c); }
    int row=0; for (int i=0;i<int(s.rows.size());++i) if (s.rows[size_t(i)].id==keep && keep) row=i;
    ShowWindow(s.empty,s.rows.empty()?SW_SHOWNA:SW_HIDE); ShowWindow(s.page,s.rows.empty()?SW_HIDE:SW_SHOWNA); if (s.rows.empty()) { s.chosen=0; ShowWindow(s.failures,SW_HIDE); enable(s); place(s); } else choose(s,row); InvalidateRect(s.head,nullptr,FALSE);
}
inline void layout(State& s) {
    RECT r={}; GetClientRect(s.window,&r); const int w=MulDiv(r.right,96,int(ui::dpi)),h=MulDiv(r.bottom,96,int(ui::dpi)),bottom=h-52;
    ui::place(s.head,20,14,w-40,50); ui::place(s.page,20,74,w-40,std::max(40,bottom-86)); ui::place(s.empty,20,74,w-40,std::max(40,bottom-86)); ui::actionBar(s.window,bottom); ui::place(s.close,w-20-104,bottom+10,104,32); place(s); InvalidateRect(s.window,nullptr,FALSE);
}
inline void finish(State& s,Do action) { s.action=action; s.id=s.rows.empty()?0:s.rows[size_t(s.chosen)].id; s.done=true; DestroyWindow(s.window); }
inline LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) { // the window and its scrolling page share it
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (m==WM_NCCREATE) { s=static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s)); if (!s->window) s->window=h; return DefWindowProcW(h,m,w,l); }
    if (!s) return DefWindowProcW(h,m,w,l);
    LRESULT result=0; if (ui::paintSurface(h,m,result)) return result;
    const bool page=h==s->page;
    switch (m) {
    case WM_CREATE:
        if (h!=s->window) { ui::surface(h); return 0; }
        ui::init(h); ui::surface(h); if (HWND logo=GetDlgItem(h,9000)) ShowWindow(logo,SW_HIDE);
        s->head=CreateWindowExW(0,L"STATIC",L"Transfer history. Copies and moves since Fixmere Files was started.",WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(HeadId)),GetModuleHandleW(nullptr),nullptr);
        s->page=CreateWindowExW(WS_EX_CONTROLPARENT,L"FixmereTransferHistory",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|WS_CLIPCHILDREN,0,0,1,1,h,nullptr,GetModuleHandleW(nullptr),s); if (!s->page) return -1; ui::modern(s->page);
        s->empty=CreateWindowExW(0,L"STATIC",L"No transfers yet. Copies and moves appear here when they finish.",WS_CHILD|SS_OWNERDRAW,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(EmptyId)),GetModuleHandleW(nullptr),nullptr); SetWindowPos(s->empty,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        s->failures=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|SS_OWNERDRAW,0,0,1,1,s->page,reinterpret_cast<HMENU>(INT_PTR(FailuresId)),GetModuleHandleW(nullptr),nullptr);
        { static const struct { const wchar_t* text; wchar_t glyph; } all[6]={{L"Retry failed",0xE72C},{L"Copy again",0xE8C8},{L"Open target",0xE838},{L"Open source",0xE8B7},{L"View log",0xE8A5},{L"Save log",0xE74E}};
          for (int i=0;i<6;++i) { s->actions[i]=ui::glyphButton(s->page,all[i].text,RetryId+i,all[i].glyph); SetPropW(s->actions[i],L"FixmereGlyphOutline",reinterpret_cast<HANDLE>(1)); } }
        s->close=ui::button(h,L"Close",IDCANCEL); fill(*s); SetTimer(h,1,300,nullptr); layout(*s); return 0;
    case WM_SIZE: if (page) { if (!s->lines.empty()) place(*s); } else if (s->page && s->close) layout(*s); return 0;
    case WM_DPICHANGED: if (!page) { ui::changeDpi(h,w,l); for (HWND c=GetWindow(s->page,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)) SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(ui::body),FALSE); layout(*s); } return 0;
    case WM_GETMINMAXINFO: if (!page) { reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={ui::d(560),ui::d(320)}; return 0; } break;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: return ui::color(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    case WM_VSCROLL: if (page) { SCROLLINFO bar={sizeof(bar),SIF_ALL,0,0,0,0,0}; GetScrollInfo(h,SB_VERT,&bar); int to=s->scroll; switch (LOWORD(w)) { case SB_LINEUP: to-=40; break; case SB_LINEDOWN: to+=40; break; case SB_PAGEUP: to-=int(bar.nPage); break; case SB_PAGEDOWN: to+=int(bar.nPage); break; case SB_THUMBTRACK: to=bar.nTrackPos; break; case SB_TOP: to=0; break; case SB_BOTTOM: to=s->content; break; } s->target=to; scrollTo(*s,to); } return 0;
    case WM_MOUSEWHEEL: if (!page) return SendMessageW(s->page,m,w,l);
        { RECT r={}; GetClientRect(h,&r); const int delta=GET_WHEEL_DELTA_WPARAM(w),from=GetPropW(h,L"FixmereGlide")?s->target:s->scroll; s->target=std::clamp(from-delta*90/WHEEL_DELTA,0,std::max(0,s->content-MulDiv(r.bottom,96,int(ui::dpi))));
          if (!ui::glideOn() || delta%WHEEL_DELTA) scrollTo(*s,s->target); else { SetPropW(h,L"FixmereGlide",reinterpret_cast<HANDLE>(1)); SetTimer(h,2,10,nullptr); } } return 0;
    case WM_TIMER:
        if (page) { scrollTo(*s,ui::glideStep(s->scroll,s->target)); if (s->scroll==s->target) { KillTimer(h,2); RemovePropW(h,L"FixmereGlide"); } return 0; }
        if (s->revision && s->revision()!=s->seen) { const bool had=GetFocus() && IsChild(s->page,GetFocus()); fill(*s); if (had && !s->lines.empty()) SetFocus(s->lines[size_t(s->chosen)]); }
        else if (s->busy && s->busy()!=s->wasBusy) enable(*s);
        return 0;
    case WM_DRAWITEM: {
        auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(l); const int id=int(d->CtlID);
        if (id>=LineId && id<LineId+int(s->rows.size())) { ui::buffered(d,[&](DRAWITEMSTRUCT* q){drawLine(q,s->rows[size_t(id-LineId)],id-LineId==s->chosen);}); return TRUE; }
        if (id==FailuresId) { if (!s->rows.empty()) ui::buffered(d,[&](DRAWITEMSTRUCT* q){drawFailures(q,s->rows[size_t(s->chosen)]);}); return TRUE; }
        if (id==HeadId || id==EmptyId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q) { RECT r=q->rcItem; HBRUSH b=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground); FillRect(q->hDC,&r,b); DeleteObject(b);
            if (id==HeadId) { words(q->hDC,L"Transfer history",{r.left,r.top,r.right,r.top+ui::d(30)},ui::title,ui::ink); words(q->hDC,L"Copies and moves since Fixmere Files was started. Pick one to see what you can do with it.",{r.left,r.top+ui::d(30),r.right,r.bottom},ui::captionFont,ui::muted); return; }
            const int mid=(r.top+r.bottom)/2; ui::glyph(q->hDC,{r.left,mid-ui::d(60),r.right,mid-ui::d(16)},0xE81C,ui::ruleStrong(),32); words(q->hDC,L"No transfers yet",{r.left,mid-ui::d(8),r.right,mid+ui::d(14)},ui::section,ui::ink,DT_CENTER);
            words(q->hDC,L"Copies and moves appear here when they finish.",{r.left,mid+ui::d(16),r.right,mid+ui::d(36)},ui::body,ui::muted,DT_CENTER); }); return TRUE; }
        return ui::drawButton(l); }
    case WM_COMMAND: {
        const int id=LOWORD(w),code=HIWORD(w);
        if (code==BN_SETFOCUS && page) { if (id>=LineId && id<LineId+int(s->rows.size()) && id-LineId!=s->chosen && GetKeyState(VK_LBUTTON)>=0) choose(*s,id-LineId); reveal(*s,reinterpret_cast<HWND>(l)); return 0; }
        if (code!=BN_CLICKED) return 0;
        if (id>=LineId && id<LineId+int(s->rows.size())) { if (id-LineId!=s->chosen) { choose(*s,id-LineId); reveal(*s,s->actions[5]); reveal(*s,s->lines[size_t(s->chosen)]); } return 0; }
        if (id==IDCANCEL) { finish(*s,Do::Nothing); return 0; }
        if (s->rows.empty() || (id<=RepeatId && s->busy && s->busy())) return 0;
        const std::wstring log=s->rows[size_t(s->chosen)].log;
        switch (id) { case RetryId: finish(*s,Do::Retry); break; case RepeatId: finish(*s,Do::Repeat); break; case DestinationId: finish(*s,Do::Destination); break; case SourceId: finish(*s,Do::Source); break;
            case ViewLogId: if (s->viewLog) s->viewLog(s->window,log); break; case SaveLogId: if (s->saveLog) s->saveLog(s->window,log); break; }
        return 0; }
    case WM_CLOSE: finish(*s,Do::Nothing); return 0;
    case WM_DESTROY: ui::clearCards(h); if (page) RemovePropW(h,L"FixmereGlide"); else ui::actionBar(h,-1); return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
inline HWND create(HWND owner,State& s) {
    WNDCLASSW c={}; c.lpfnWndProc=proc; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"FixmereTransferHistory"; c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)); RegisterClassW(&c);
    HWND h=CreateWindowExW(0,c.lpszClassName,L"Fixmere Files - Transfer history",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,100,100,owner,nullptr,c.hInstance,&s); if (!h) return nullptr;
    MONITORINFO info={sizeof(info)}; GetMonitorInfoW(MonitorFromWindow(owner?owner:h,MONITOR_DEFAULTTONEAREST),&info); const RECT work=info.rcWork; RECT over=work; if (owner) GetWindowRect(owner,&over);
    const LONG width=std::min<LONG>(ui::d(900),work.right-work.left-ui::d(16)),height=std::min<LONG>(ui::d(600),work.bottom-work.top-ui::d(16));
    SetWindowPos(h,nullptr,std::clamp<LONG>(over.left+(over.right-over.left-width)/2,work.left,std::max(work.left,work.right-width)),std::clamp<LONG>(over.top+(over.bottom-over.top-height)/2,work.top,std::max(work.top,work.bottom-height)),width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    return h;
}
}
