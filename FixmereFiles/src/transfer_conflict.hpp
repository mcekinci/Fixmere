#pragma once
// "Already there": the new file and the existing one side by side, and one answer for every file like it.
#include "transfer_review.hpp"
namespace transfer_conflict {
using transfer_review::label;
struct Side { std::wstring folder,size,written,tag; bool newer=false; };
struct State { std::wstring name; Side fresh,there; int policy=transfer_review::Skip; bool moving=false,accepted=false,done=false; HWND window=nullptr,title=nullptr,sides=nullptr,cards[transfer_review::Policies]={},hint=nullptr,go=nullptr,cancel=nullptr; };
enum { TitleId=300,SidesId };
// Overwrite all is always in sight; "Ask me" is this window.
inline constexpr int Order[]={transfer_review::Skip,transfer_review::Newer,transfer_review::Overwrite,transfer_review::KeepBoth,transfer_review::KeepOld};
inline std::wstring age(unsigned long long seconds) {
    const auto count=[](unsigned long long n,const wchar_t* one) { return std::to_wstring(n)+one+(n==1?L"":L"s"); };
    return seconds>=2*86400 ? count(seconds/86400,L" day") : seconds>=7200 ? count(seconds/3600,L" hour") : seconds>=60 ? count(seconds/60,L" minute") : count(seconds,L" second");
}
// order: 1 the new file is newer, -1 the existing one is, 0 the same date
inline void tags(State& s,int order,unsigned long long seconds) {
    s.fresh.newer=order>0; s.there.newer=order<0;
    s.fresh.tag=order>0?L"Newer by "+age(seconds):order<0?L"Older":L"Same date"; s.there.tag=order<0?L"Newer by "+age(seconds):order>0?L"Older":L"Same date";
}
inline void drawSides(const DRAWITEMSTRUCT* q,const State& s) {
    HDC dc=q->hDC; const RECT r=q->rcItem; const int gap=ui::d(12),half=(r.right-r.left-gap)/2,line=ui::d(20);
    HBRUSH ground=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground); FillRect(dc,&r,ground); DeleteObject(ground);
    const auto side=[&](int left,const wchar_t* caption,const Side& f,wchar_t glyph,COLORREF tile,COLORREF ink) {
        const RECT box={left,r.top,left+half,r.bottom}; ui::roundRect(dc,box,ui::d(8),ui::white,ui::hairline());
        const int size=ui::d(36),x=left+ui::d(14),mid=(r.top+r.bottom)/2; const RECT icon={x,mid-size/2,x+size,mid+size/2};
        ui::roundRect(dc,icon,ui::d(10),ui::highContrast?GetSysColor(COLOR_WINDOW):tile,ui::highContrast?ui::ink:CLR_NONE); ui::glyph(dc,icon,glyph,ui::highContrast?ui::ink:ink,18);
        const int text=icon.right+ui::d(12),right=box.right-ui::d(12); int y=mid-2*line;
        const RECT head={text,y,right,y+line}; const LONG end=f.tag.empty() ? right : ui::chip(dc,head,f.tag,f.newer?progress_card::Good:progress_card::Info).left-ui::d(6); label(dc,caption,{text,y,end,y+line},ui::captionFont,ui::muted); y+=line;
        label(dc,f.written,{text,y,right,y+line},ui::strong,ui::ink); y+=line;
        label(dc,f.size,{text,y,right,y+line},ui::body,ui::ink); y+=line;
        label(dc,f.folder,{text,y,right,y+line},ui::captionFont,ui::muted,DT_PATH_ELLIPSIS|DT_END_ELLIPSIS);
    };
    side(r.left,L"New file",s.fresh,0xE8A5,RGB(253,244,226),RGB(178,120,20)); side(r.right-half,L"Already there",s.there,0xEDA2,RGB(224,242,239),RGB(22,122,115));
}
inline int contentHeight(bool tight) { return tight ? 10+44+6+92+8+2*44+4+20+52 : 18+48+10+106+14+2*72+4+20+16+60; }
inline void layout(State& s) {
    RECT r={}; GetClientRect(s.window,&r); const int w=MulDiv(r.right,96,int(ui::dpi)),h=MulDiv(r.bottom,96,int(ui::dpi)); const bool tight=h+6<contentHeight(false); /* the scale rounds a few pixels away */
    const int m=tight?14:20,in=w-2*m,card=tight?40:64,wide=(in-20)/3; int y=tight?10:18;
    ui::place(s.title,m,y,in,tight?44:48); y+=tight?50:58;
    ui::place(s.sides,m,y,in,tight?92:106); y+=tight?100:120;
    for (int i=0;i<5;++i) ui::place(s.cards[Order[i]],m+i%3*(wide+10),y+i/3*(card+(tight?4:8)),wide,card); y+=2*(card+(tight?4:8))+4;
    ui::place(s.hint,m,y,in,20);
    const int foot=h-(tight?44:52); ui::actionBar(s.window,foot-(tight?2:4));
    ui::place(s.cancel,w-m-124,foot+6,124,32); ui::place(s.go,w-m-124-8-120,foot+6,120,32); InvalidateRect(s.window,nullptr,FALSE);
}
inline void choose(State& s,int policy) {
    s.policy=policy; ui::choose(s.cards,transfer_review::Policies,policy); // one Tab stop, the arrow keys move inside the group
    for (int i:Order) { const LONG_PTR style=GetWindowLongPtrW(s.cards[i],GWL_STYLE); SetWindowLongPtrW(s.cards[i],GWL_STYLE,i==policy?style|WS_TABSTOP:style&~LONG_PTR(WS_TABSTOP)); }
    SetWindowTextW(s.hint,transfer_review::card(policy).hint); InvalidateRect(s.hint,nullptr,TRUE);
}
inline void finish(State& s,bool accept) { s.accepted=accept; s.done=true; DestroyWindow(s.window); }
inline LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (m==WM_NCCREATE) { s=static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); s->window=h; SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s)); }
    if (!s) return DefWindowProcW(h,m,w,l);
    LRESULT result=0; if (ui::paintSurface(h,m,result)) return result;
    switch (m) {
    case WM_CREATE: {
        ui::init(h); ui::surface(h); if (HWND logo=GetDlgItem(h,9000)) ShowWindow(logo,SW_HIDE);
        const auto painted=[&](int id,const std::wstring& name) { return CreateWindowExW(0,L"STATIC",name.c_str(),WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr); };
        const auto spoken=[](const wchar_t* what,const Side& f) { return std::wstring(what)+L": "+f.written+L", "+f.size+L", "+f.tag+L", "+f.folder+L". "; };
        s->title=painted(TitleId,s->name+L" is already there. Your answer counts for every file in this transfer that already exists."); s->sides=painted(SidesId,spoken(L"New file",s->fresh)+spoken(L"File already there",s->there));
        for (int i:Order) s->cards[i]=ui::button(h,transfer_review::card(i).title,transfer_review::CardId+i);
        s->hint=ui::text(h,L"",0,ui::captionFont,SS_ENDELLIPSIS);
        s->go=ui::button(h,L"Continue",IDOK); SetPropW(s->go,L"FixmerePrimary",reinterpret_cast<HANDLE>(1)); s->cancel=ui::button(h,s->moving?L"Cancel move":L"Cancel copy",IDCANCEL);
        if (!s->title || !s->sides || !s->hint || !s->go || !s->cancel) return -1; for (int i:Order) if (!s->cards[i]) return -1;
        for (HWND c:{s->cards[Order[0]],s->hint,s->go}) SetWindowLongPtrW(c,GWL_STYLE,GetWindowLongPtrW(c,GWL_STYLE)|WS_GROUP);
        choose(*s,s->policy); layout(*s); return 0;
    }
    case WM_SIZE: if (s->sides) layout(*s); return 0;
    case WM_DPICHANGED: ui::changeDpi(h,w,l); layout(*s); return 0;
    case WM_GETMINMAXINFO: { if (!s->sides) break; const RECT work=transfer_review::workArea(h); reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={std::min<LONG>(ui::d(560),work.right-work.left),std::min<LONG>(ui::d(contentHeight(true)+32),work.bottom-work.top)}; return 0; }
    case WM_NOTIFY: if (ui::customDraw(l,result)) return result; break;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: return ui::color(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    case WM_DRAWITEM: {
        auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(l); const int id=int(d->CtlID);
        if (id>=transfer_review::CardId && id<transfer_review::CardId+transfer_review::Policies) { ui::buffered(d,[&](DRAWITEMSTRUCT* q){transfer_review::drawCard(q,id-transfer_review::CardId,s->policy==id-transfer_review::CardId);}); return TRUE; }
        if (id==SidesId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q){drawSides(q,*s);}); return TRUE; }
        if (id==TitleId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q) { const RECT r=q->rcItem; HBRUSH b=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground); FillRect(q->hDC,&r,b); DeleteObject(b);
            label(q->hDC,s->name+L" is already there",{r.left,r.top,r.right,r.top+ui::d(26)},ui::section,ui::ink); label(q->hDC,L"Your answer counts for every file in this transfer that already exists.",{r.left,r.top+ui::d(26),r.right,r.top+ui::d(44)},ui::captionFont,ui::muted); }); return TRUE; }
        return ui::drawButton(l); }
    case WM_COMMAND: {
        const int id=LOWORD(w),code=HIWORD(w),policy=id-transfer_review::CardId;
        if (policy>=0 && policy<transfer_review::Policies) { if ((code==BN_CLICKED || code==BN_SETFOCUS) && s->policy!=policy) choose(*s,policy); return 0; }
        if (code==BN_CLICKED && (id==IDOK || id==IDCANCEL)) finish(*s,id==IDOK);
        return 0; }
    case WM_CLOSE: finish(*s,false); return 0;
    case WM_DESTROY: ui::clearCards(h); ui::actionBar(h,-1); s->window=nullptr; return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
inline HWND create(HWND owner,State& s) {
    WNDCLASSW c={}; c.lpfnWndProc=proc; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"FixmereTransferConflict"; c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)); RegisterClassW(&c);
    HWND h=CreateWindowExW(0,c.lpszClassName,L"Fixmere Files - File already exists",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN,0,0,100,100,owner,nullptr,c.hInstance,&s); if (!h) return nullptr;
    transfer_review::openOver(h,owner,680,contentHeight(false));
    return h;
}
}
