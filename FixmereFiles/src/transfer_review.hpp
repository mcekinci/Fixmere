#pragma once
// "Start copy" / "Start move": where from, where to, does it fit, and what happens to files that already exist.
// It only collects the answers. The caller gives the facts and starts the transfer.
#include "../../src/native_ui.hpp"
#include <functional>
#include <string>
#include <vector>
namespace transfer_review {
// The order the transfer uses (policyChoices in app.cpp).
enum Policy { Ask,Overwrite,Skip,KeepBoth,Newer,KeepOld,Policies };
struct Note { int level; std::wstring text; };                  // level as in ui::tone: 0 information, 2 warning, 3 error
struct Facts {
    std::wstring from,to,amount,target;                         // target: "Local disk, NTFS, 747 GB free"
    std::wstring existing;                                      // "3 files already exist", empty when none
    bool moving=false,verifyLocked=false,removable=false;
    bool spaceKnown=false; unsigned long long planned=0,free=0,total=0; std::wstring freeNow,freeAfter; // freeAfter: "702 GB free after" or "12 GB too little"
    std::vector<Note> notes; std::vector<std::wstring> categories;
    bool beside=false,mayStart=true,startFirst=false;           // another transfer runs: start now or wait in line; startFirst: starting now is the better choice
};
struct State {
    Facts facts; int policy=Ask,category=0; bool verify=false,accepted=false,now=false,done=false,more=false; // now: start beside the running ones
    std::function<bool()> canceled;
    bool counting=false; int opened=Ask; std::function<bool(Facts&)> count; // the files are still being counted; count: the numbers so far, true when they are final
    HWND window=nullptr,route=nullptr,space=nullptr,question=nullptr,cards[Policies]={},hint=nullptr,moreButton=nullptr,only=nullptr,category_=nullptr,verify_=nullptr,verifyNote=nullptr,notes=nullptr,notesBack=nullptr,start=nullptr,queue=nullptr,cancel=nullptr;
};
enum { CardId=200,MoreId=220,CategoryId,VerifyId,RouteId,SpaceId,NotesId,NotesBackId,HintId,QuestionId,QueueId };
struct CardText { const wchar_t* title; const wchar_t* about; wchar_t glyph; const wchar_t* hint; };
inline const CardText& card(int policy) {
    static const CardText all[Policies]={
        {L"Ask me",L"Decide at the first one",0xE897,L"Fixmere asks at the first file that already exists. Your answer then counts for the whole transfer."},
        {L"Overwrite all",L"The new files win",0xE8AB,L"Every file that already exists is replaced. Their old content is gone, so check the destination first."},
        {L"Skip",L"Leave what is there",0xE893,L"Files that already exist stay as they are. In a move, the original of a skipped file stays too."},
        {L"Keep both",L"Number the new one",0xE8C8,L"The file that is there stays. The new one gets a number behind its name."},
        {L"Newer only",L"Replace older files",0xE823,L"A file is replaced only when the one you copy is newer."},
        {L"Keep old as .old",L"Rename, then copy",0xE8AC,L"The file that is there is renamed to name.old, then the new one is copied."}};
    return all[policy];
}
inline constexpr int Main[]={Ask,Skip,Newer,Overwrite},Extra[]={KeepBoth,KeepOld};
inline void label(HDC dc,const std::wstring& text,RECT r,HFONT font,COLORREF ink,UINT extra=DT_END_ELLIPSIS) {
    auto old=SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,ink);
    DrawTextW(dc,text.c_str(),-1,&r,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|extra); SelectObject(dc,old);
}
inline void drawRoute(const DRAWITEMSTRUCT* q,const Facts& f,bool counting) {
    HDC dc=q->hDC; const RECT r=q->rcItem; const int gap=ui::d(56),half=(r.right-r.left-gap)/2,h=r.bottom-r.top; const bool tall=h>=ui::d(92);
    HBRUSH ground=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground); FillRect(dc,&r,ground); DeleteObject(ground);
    const auto place=[&](int left,const wchar_t* caption,const std::wstring& path,const std::wstring& about,wchar_t glyph,COLORREF tile,COLORREF ink) {
        const RECT box={left,r.top,left+half,r.bottom}; ui::roundRect(dc,box,ui::d(8),ui::white,ui::hairline());
        const int size=ui::d(tall?48:36),x=left+ui::d(14),y=r.top+(h-size)/2; const RECT icon={x,y,x+size,y+size};
        ui::roundRect(dc,icon,ui::d(10),ui::highContrast?GetSysColor(COLOR_WINDOW):tile,ui::highContrast?ui::ink:CLR_NONE); ui::glyph(dc,icon,glyph,ui::highContrast?ui::ink:ink,tall?24:18);
        const int text=icon.right+ui::d(12),right=box.right-ui::d(12),mid=(r.top+r.bottom)/2;
        label(dc,caption,{text,mid-ui::d(32),right,mid-ui::d(13)},ui::captionFont,ui::muted);
        label(dc,path,{text,mid-ui::d(13),right,mid+ui::d(9)},ui::strong,ui::ink,DT_PATH_ELLIPSIS|DT_END_ELLIPSIS);
        label(dc,about,{text,mid+ui::d(11),right,mid+ui::d(31)},ui::captionFont,ui::muted);
    };
    place(r.left,L"From",f.from,counting?L"Counting: "+f.amount:f.amount,0xE8B7,RGB(253,244,226),RGB(178,120,20));
    place(r.right-half,L"To",f.to,f.target,f.removable?0xE88E:0xEDA2,RGB(224,242,239),RGB(22,122,115));
    const int cx=(r.left+r.right)/2,cy=(r.top+r.bottom)/2,s=ui::d(17); const RECT dot={cx-s,cy-s,cx+s,cy+s};
    ui::roundRect(dc,dot,s,ui::accent,CLR_NONE); ui::glyph(dc,dot,f.moving?0xE8DE:0xE72A,ui::highContrast?GetSysColor(COLOR_HIGHLIGHTTEXT):RGB(255,255,255),14);
}
// used | this copy | free. Red when it does not fit.
inline void drawSpace(const DRAWITEMSTRUCT* q,const Facts& f) {
    HDC dc=q->hDC; const RECT r=q->rcItem; HBRUSH back=CreateSolidBrush(ui::white); FillRect(dc,&r,back); DeleteObject(back);
    const RECT line={r.left,r.top,r.right,r.top+ui::d(20)};
    if (!f.spaceKnown) { label(dc,f.freeNow,line,ui::body,ui::muted); return; }
    const bool fits=f.planned<=f.free; COLORREF tint,bad; ui::tone(progress_card::Bad,tint,bad);
    const COLORREF used=ui::highContrast?GetSysColor(COLOR_WINDOWTEXT):RGB(150,170,190),mine=ui::highContrast?GetSysColor(COLOR_HIGHLIGHT):fits?RGB(42,157,143):bad;
    label(dc,L"Space at the destination",line,ui::strong,ui::ink);
    { auto old=SelectObject(dc,ui::body); SetTextColor(dc,fits?ui::muted:bad); RECT t=line; const auto s=f.freeNow+L", "+f.freeAfter; DrawTextW(dc,s.c_str(),-1,&t,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS); SelectObject(dc,old); }
    const RECT bar={r.left,r.top+ui::d(26),r.right,r.top+ui::d(38)}; const int w=bar.right-bar.left,round=ui::d(6);
    ui::roundRect(dc,bar,round,ui::tintFill(),ui::highContrast?ui::ink:CLR_NONE);
    const double total=double(f.total?f.total:1),usedShare=double(f.total-std::min(f.free,f.total))/total,mineShare=std::min(double(f.planned)/total,1-usedShare);
    const int a=int(w*usedShare),b=std::min(w,a+std::max(f.planned?ui::d(4):0,int(w*(fits?mineShare:1-usedShare))));
    HRGN shape=CreateRoundRectRgn(bar.left,bar.top,bar.right+1,bar.bottom+1,2*round,2*round); SelectClipRgn(dc,shape); DeleteObject(shape);
    const auto part=[&](int from,int to,COLORREF c) { if (to<=from) return; const RECT p={bar.left+from,bar.top,bar.left+to,bar.bottom}; HBRUSH brush=CreateSolidBrush(c); FillRect(dc,&p,brush); DeleteObject(brush); };
    part(0,a,used); part(a,b,mine); if (a&&b>a) part(a,a+std::max(1,ui::d(1)),ui::white);
    SelectClipRgn(dc,nullptr);
    if (r.bottom-r.top<ui::d(56)) return;
    int x=r.left; const auto key=[&](COLORREF c,const wchar_t* name) { const int y=r.top+ui::d(46),s=ui::d(10); ui::roundRect(dc,{x,y+ui::d(4),x+s,y+ui::d(4)+s},ui::d(3),c,ui::highContrast?ui::ink:c==ui::tintFill()?ui::rule():CLR_NONE); x+=s+ui::d(6);
        auto old=SelectObject(dc,ui::captionFont); SIZE size={}; GetTextExtentPoint32W(dc,name,int(wcslen(name)),&size); SelectObject(dc,old); label(dc,name,{x,y,x+size.cx+2,y+ui::d(18)},ui::captionFont,ui::muted); x+=size.cx+ui::d(18); };
    key(used,L"In use"); key(mine,f.moving?L"This move":L"This copy"); key(ui::tintFill(),L"Free");
}
inline void drawChoice(const DRAWITEMSTRUCT* q,const CardText& c,bool chosen) {
    HDC dc=q->hDC; const RECT r=q->rcItem; const bool tall=r.bottom-r.top>=ui::d(60),off=(q->itemState&ODS_DISABLED)!=0;
    HBRUSH back=CreateSolidBrush(ui::surfaceBack(q->hwndItem)); FillRect(dc,&r,back); DeleteObject(back);
    const COLORREF line=ui::highContrast?GetSysColor(chosen?COLOR_HIGHLIGHT:COLOR_WINDOWTEXT):chosen?ui::accent:ui::controlEdge();
    ui::roundRect(dc,r,ui::d(8),ui::choiceFill(chosen,q),line,chosen?float(ui::d(2)):1.f);
    const RECT icon={r.left+ui::d(8),r.top,r.left+ui::d(38),r.bottom}; ui::glyph(dc,icon,c.glyph,ui::highContrast?ui::ink:chosen?ui::accent:RGB(80,106,130),18);
    const int x=icon.right+ui::d(6),right=r.right-ui::d(8),mid=(r.top+r.bottom)/2; const COLORREF ink=off?RGB(146,157,168):ui::ink;
    label(dc,c.title,tall?RECT{x,mid-ui::d(20),right,mid}:RECT{x,r.top,right,r.bottom},ui::strong,ink); if (tall) label(dc,c.about,{x,mid,right,mid+ui::d(19)},ui::captionFont,ui::muted);
    if ((q->itemState&ODS_FOCUS) && !(q->itemState&ODS_NOFOCUSRECT)) { RECT focus=r; InflateRect(&focus,-ui::d(4),-ui::d(4)); DrawFocusRect(dc,&focus); }
}
inline void drawCard(const DRAWITEMSTRUCT* q,int policy,bool chosen) { drawChoice(q,card(policy),chosen); }
inline int notesHeight(const State& s) { int lines=0; for (const auto& n:s.facts.notes) lines+=1+int(n.text.size())/105; /* a long one takes two */ return lines?std::min(118,20+18*lines):0; }
inline int notesLevel(const State& s) { int level=0; for (const auto& n:s.facts.notes) level=std::max(level,n.level); return level; }
// Heights in DIP of the roomy and the tight form; a small screen or a high scale gets the tight one.
inline int contentHeight(const State& s,bool tight) {
    const int notes=notesHeight(s); return tight ? 12+72+8+58+8+22+4+40+4+20+4+32+(s.more?44:0)+36+(notes?std::min(notes,60)+8:0)+52
        : 20+100+12+86+14+24+4+64+6+20+6+32+(s.more?72:0)+44+(notes?notes+12:0)+60;
}
inline void layout(State& s) {
    RECT r={}; GetClientRect(s.window,&r); const int w=MulDiv(r.right,96,int(ui::dpi)),h=MulDiv(r.bottom,96,int(ui::dpi)); const bool tight=h<contentHeight(s,false);
    const int m=tight?14:20,in=w-2*m; int y=tight?12:20; ui::clearCards(s.window);
    const auto take=[&](int height,int gap) { const int at=y; y+=height+gap; return at; };
    { const int height=tight?72:100; ui::place(s.route,m,take(height,tight?8:12),in,height); }
    { const int height=tight?58:86,at=take(height,tight?8:14); ui::card(s.window,m,at,in,height); ui::place(s.space,m+16,at+10,in-32,height-(tight?16:18)); }
    ui::place(s.question,m,take(tight?22:24,4),in,tight?22:24);
    const int cardH=tight?40:64,cardW=(in-3*10)/4; const auto column=[&](int i) { return m+i*(cardW+10); };
    { const int at=take(cardH,tight?4:6); for (int i=0;i<4;++i) ui::place(s.cards[Main[i]],column(i),at,cardW,cardH); }
    ui::place(s.hint,m,take(20,tight?4:6),in,20);
    { const int at=take(28,4); ui::place(s.moreButton,m,at,136,26); }
    for (int i=0;i<2;++i) ShowWindow(s.cards[Extra[i]],s.more?SW_SHOWNA:SW_HIDE);
    ShowWindow(s.only,s.more?SW_SHOWNA:SW_HIDE); ShowWindow(s.category_,s.more?SW_SHOWNA:SW_HIDE);
    if (s.more) { const int at=take(cardH,tight?4:8); for (int i=0;i<2;++i) ui::place(s.cards[Extra[i]],column(i),at,cardW,cardH);
        ui::place(s.only,column(2)+4,at,2*cardW+6,18); ui::place(s.category_,column(2)+4,at+(tight?16:24),2*cardW+6,240); }
    { const int at=take(28,tight?8:16); ui::place(s.verify_,m,at,220,28); ui::place(s.verifyNote,m+228,at+5,in-228,20); }
    const int foot=h-(tight?44:52); ui::actionBar(s.window,foot-(tight?2:4));
    if (s.notes) { const int height=std::max(24,std::min(notesHeight(s),foot-(tight?6:12)-y)); ui::place(s.notesBack,m,y,in,height); ui::place(s.notes,m+40,y+8,in-48,height-14); }
    ui::place(s.cancel,w-m-104,foot+6,104,32); ui::place(s.start,w-m-104-8-132,foot+6,132,32); if (s.queue) ui::place(s.queue,w-m-104-2*(8+132),foot+6,132,32);
    InvalidateRect(s.window,nullptr,FALSE);
}
inline void choosePolicy(State& s,int policy) {
    s.policy=policy; ui::choose(s.cards,Policies,policy);
    // One Tab stop for the group, as with radio buttons; the arrow keys move inside it.
    for (int i=0;i<Policies;++i) { const LONG_PTR style=GetWindowLongPtrW(s.cards[i],GWL_STYLE); SetWindowLongPtrW(s.cards[i],GWL_STYLE,i==policy?style|WS_TABSTOP:style&~LONG_PTR(WS_TABSTOP)); }
    SetWindowTextW(s.hint,card(policy).hint); InvalidateRect(s.hint,nullptr,TRUE);
}
inline SIZE outerSize(const State& s,const RECT& work) {
    RECT all={},inside={}; GetWindowRect(s.window,&all); GetClientRect(s.window,&inside); // the real frame: its height differs by scale and theme
    const RECT r={0,0,ui::d(780)+(all.right-all.left-inside.right),ui::d(contentHeight(s,false))+1+(all.bottom-all.top-inside.bottom)};
    return {std::min<LONG>(r.right-r.left,work.right-work.left-ui::d(16)),std::min<LONG>(r.bottom-r.top,work.bottom-work.top-ui::d(16))};
}
inline RECT workArea(HWND w) { MONITORINFO info={sizeof(info)}; if (GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&info)) return info.rcWork; RECT r={}; SystemParametersInfoW(SPI_GETWORKAREA,0,&r,0); return r; }
// Sizes a new window for a client area in DIP and centres it over its owner, inside the screen.
inline void openOver(HWND h,HWND owner,int width,int height) {
    RECT all={},inside={}; GetWindowRect(h,&all); GetClientRect(h,&inside); const RECT work=workArea(owner?owner:h); RECT over=work; if (owner) GetWindowRect(owner,&over); // the real frame: its height differs by scale and theme
    const LONG cx=std::min<LONG>(ui::d(width)+(all.right-all.left-inside.right),work.right-work.left-ui::d(16)),cy=std::min<LONG>(ui::d(height)+1+(all.bottom-all.top-inside.bottom),work.bottom-work.top-ui::d(16));
    SetWindowPos(h,nullptr,std::clamp<LONG>(over.left+(over.right-over.left-cx)/2,work.left,std::max(work.left,work.right-cx)),std::clamp<LONG>(over.top+(over.bottom-over.top-cy)/2,work.top,std::max(work.top,work.bottom-cy)),cx,cy,SWP_NOZORDER|SWP_NOACTIVATE);
}
inline void fit(State& s) { // the height follows "More choices"; the window stays on its screen
    if (IsZoomed(s.window)) return;
    const RECT work=workArea(s.window); const SIZE size=outerSize(s,work); RECT at={}; GetWindowRect(s.window,&at);
    const LONG x=std::clamp<LONG>(at.left,work.left,std::max(work.left,work.right-size.cx)),y=std::clamp<LONG>(at.top,work.top,std::max(work.top,work.bottom-size.cy));
    SetWindowPos(s.window,nullptr,x,y,size.cx,size.cy,SWP_NOZORDER|SWP_NOACTIVATE);
}
inline void setMore(State& s,bool on) {
    s.more=on; SetWindowTextW(s.moreButton,on?L"Fewer choices":L"More choices"); SetPropW(s.moreButton,L"FixmereLinkGlyph",reinterpret_cast<HANDLE>(static_cast<INT_PTR>(on?0xE70E:0xE70D)));
    if (!on && (s.policy==KeepBoth||s.policy==KeepOld)) choosePolicy(s,Ask); // never leave a hidden answer active
    if (!on && s.category) { s.category=0; SendMessageW(s.category_,CB_SETCURSEL,0,0); }
}
// The notes and the buttons below them: made again when the count is finished, because only then it is known which ones there are.
inline void makeFoot(State& s) {
    const HWND h=s.window; const Facts& f=s.facts;
    for (HWND* c:{&s.notes,&s.notesBack,&s.queue,&s.start,&s.cancel}) { if (*c) DestroyWindow(*c); *c=nullptr; }
    if (!f.notes.empty()) { std::wstring text; for (const auto& n:f.notes) text+=(text.empty()?L"":L"\r\n")+n.text;
        s.notesBack=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(NotesBackId)),GetModuleHandleW(nullptr),nullptr); SetWindowLongPtrW(s.notesBack,GWL_STYLE,GetWindowLongPtrW(s.notesBack,GWL_STYLE)|WS_CLIPSIBLINGS);
        s.notes=CreateWindowExW(0,L"EDIT",text.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_GROUP|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(NotesId)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(s.notes,WM_SETFONT,reinterpret_cast<WPARAM>(ui::body),FALSE); SetWindowPos(s.notes,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); SetWindowPos(s.notesBack,s.notes,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); ui::autoScroll(s.notes); }
    if (f.beside) { s.queue=ui::glyphButton(h,L"Add to queue",QueueId,0xE823); SetPropW(s.queue,L"FixmereGlyphOutline",reinterpret_cast<HANDLE>(1)); }
    s.start=ui::glyphButton(h,f.beside?L"Start now":f.moving?L"Start move":L"Start copy",IDOK,0xE768); SetPropW(s.start,L"FixmereGlyphOutline",reinterpret_cast<HANDLE>(1)); EnableWindow(s.start,f.mayStart && !s.counting); if (s.queue) EnableWindow(s.queue,!s.counting);
    SetPropW(f.beside && !f.startFirst?s.queue:s.start,L"FixmerePrimary",reinterpret_cast<HANDLE>(1));
    s.cancel=ui::button(h,L"Cancel",IDCANCEL);
}
inline void whileCounting(Facts& f) { f.notes={{progress_card::Info,L"The files are being counted. You can already choose above. Start is available when the count is finished."}}; }
// Enter starts a copy that nothing speaks against.
inline HWND firstFocus(const State& s) {
    if (s.counting) return s.cards[s.policy];
    bool clean=!s.facts.moving && s.facts.existing.empty(); for (const auto& n:s.facts.notes) clean=clean && n.level!=progress_card::Warn && n.level!=progress_card::Bad;
    return !clean ? s.cancel : s.queue && !s.facts.startFirst ? s.queue : s.start;
}
inline void nameFacts(State& s) { // for a screen reader; the pictures are drawn from the facts
    const Facts& f=s.facts;
    SetWindowTextW(s.route,(L"From "+f.from+L", "+(s.counting?L"counting, ":L"")+f.amount+L". To "+f.to+L", "+f.target).c_str());
    SetWindowTextW(s.space,(f.spaceKnown?L"Space at the destination: "+f.freeNow+L", "+f.freeAfter:f.freeNow).c_str());
    SetWindowTextW(s.question,(L"If a file already exists"+(f.existing.empty()?std::wstring():L". "+f.existing)).c_str());
}
inline void showCount(State& s) {
    const bool finished=s.count(s.facts); s.counting=!finished;
    if (finished) {
        const HWND focus=GetFocus(); const int id=focus && GetParent(focus)==s.window ? GetDlgCtrlID(focus) : 0; const bool untouched=!id || id==CardId+s.opened;
        makeFoot(s); nameFacts(s); fit(s); layout(s);
        const HWND again=GetDlgItem(s.window,id); if (GetActiveWindow()==s.window) SetFocus(untouched || !again || !IsWindowEnabled(again) ? firstFocus(s) : again);
        ui::announce(s.route,s.facts.amount.c_str());
    } else nameFacts(s);
    for (HWND c:{s.route,s.space,s.question}) InvalidateRect(c,nullptr,FALSE);
}
inline void finish(State& s,bool accept,bool now=false) {
    if (accept && s.counting) return;
    s.now=accept && now;
    if (accept && !(s.canceled && s.canceled())) { s.verify=s.facts.verifyLocked || SendMessageW(s.verify_,BM_GETCHECK,0,0)==BST_CHECKED; s.accepted=true; }
    s.done=true; DestroyWindow(s.window);
}
inline LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (m==WM_NCCREATE) { s=static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); s->window=h; SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s)); }
    if (!s) return DefWindowProcW(h,m,w,l);
    LRESULT result=0; if (ui::paintSurface(h,m,result)) return result;
    switch (m) {
    case WM_CREATE: {
        ui::init(h); ui::surface(h); if (HWND logo=GetDlgItem(h,9000)) ShowWindow(logo,SW_HIDE);
        const auto painted=[&](int id,const std::wstring& name) { HWND c=CreateWindowExW(0,L"STATIC",name.c_str(),WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr); return c; };
        const Facts& f=s->facts;
        s->route=painted(RouteId,L"");
        s->space=painted(SpaceId,L"");
        s->question=painted(QuestionId,L""); nameFacts(*s);
        for (int i:Main) s->cards[i]=ui::button(h,card(i).title,CardId+i); for (int i:Extra) s->cards[i]=ui::button(h,card(i).title,CardId+i);
        s->hint=ui::text(h,L"",HintId,ui::captionFont,SS_ENDELLIPSIS);
        s->moreButton=ui::button(h,L"More choices",MoreId); SetPropW(s->moreButton,L"FixmereLink",reinterpret_cast<HANDLE>(1));
        SetWindowLongPtrW(s->cards[Ask],GWL_STYLE,GetWindowLongPtrW(s->cards[Ask],GWL_STYLE)|WS_GROUP); SetWindowLongPtrW(s->hint,GWL_STYLE,GetWindowLongPtrW(s->hint,GWL_STYLE)|WS_GROUP); SetWindowLongPtrW(s->moreButton,GWL_STYLE,GetWindowLongPtrW(s->moreButton,GWL_STYLE)|WS_GROUP);
        s->only=ui::text(h,L"Copy only these files",0,ui::captionFont); if (f.moving) SetWindowTextW(s->only,L"Move only these files");
        s->category_=CreateWindowExW(0,WC_COMBOBOXW,L"",WS_CHILD|WS_TABSTOP|WS_GROUP|CBS_DROPDOWNLIST|WS_VSCROLL,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(CategoryId)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(s->category_,WM_SETFONT,reinterpret_cast<WPARAM>(ui::body),FALSE); for (const auto& name:f.categories) SendMessageW(s->category_,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        SendMessageW(s->category_,CB_SETCURSEL,WPARAM(s->category),0); ui::dropdown(s->category_);
        s->verify_=CreateWindowExW(0,L"BUTTON",L"Verify copied data",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_GROUP|BS_AUTOCHECKBOX,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(VerifyId)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(s->verify_,WM_SETFONT,reinterpret_cast<WPARAM>(ui::body),FALSE); ui::toggle(s->verify_); SendMessageW(s->verify_,BM_SETCHECK,s->verify||f.verifyLocked?BST_CHECKED:BST_UNCHECKED,0); EnableWindow(s->verify_,!f.verifyLocked);
        s->verifyNote=ui::text(h,f.verifyLocked?(f.moving?L"Always on for a move: an original goes only after its copy was checked.":L"Always on when a failed move is repeated.")
            :L"Reads every copy back and compares it. Safer, but takes longer.",0,ui::captionFont,SS_ENDELLIPSIS);
        makeFoot(*s);
        for (HWND c:s->cards) if (!c) return -1; if (!s->route || !s->space || !s->category_ || !s->verify_ || !s->start || !s->cancel) return -1;
        s->opened=s->policy; choosePolicy(*s,s->policy); setMore(*s,s->policy==KeepBoth||s->policy==KeepOld||s->category>0); SetTimer(h,1,200,nullptr); layout(*s); return 0;
    }
    case WM_SIZE: if (s->route) layout(*s); return 0;
    case WM_DPICHANGED: ui::changeDpi(h,w,l); layout(*s); return 0;
    case WM_GETMINMAXINFO: { auto* size=reinterpret_cast<MINMAXINFO*>(l); if (!s->route) break; const RECT work=workArea(h); size->ptMinTrackSize={std::min<LONG>(ui::d(660),work.right-work.left),std::min<LONG>(ui::d(contentHeight(*s,true)+32),work.bottom-work.top)}; return 0; }
    case WM_NOTIFY: if (ui::customDraw(l,result)) return result; break;
    case WM_CTLCOLORSTATIC: if (reinterpret_cast<HWND>(l)==s->notes) { // the box wears the tone of its most serious line
            COLORREF tint,strong; ui::tone(notesLevel(*s),tint,strong);
            static HBRUSH brush=nullptr; static COLORREF made=CLR_INVALID; if (made!=tint) { if (brush) DeleteObject(brush); brush=CreateSolidBrush(tint); made=tint; }
            SetBkColor(reinterpret_cast<HDC>(w),tint); SetTextColor(reinterpret_cast<HDC>(w),ui::ink); return reinterpret_cast<LRESULT>(brush); }
        [[fallthrough]];
    case WM_CTLCOLORBTN: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: return ui::color(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    case WM_DRAWITEM: {
        auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(l); const int id=int(d->CtlID);
        if (id>=CardId && id<CardId+Policies) { ui::buffered(d,[&](DRAWITEMSTRUCT* q){drawCard(q,id-CardId,s->policy==id-CardId);}); return TRUE; }
        if (id==RouteId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q){drawRoute(q,s->facts,s->counting);}); return TRUE; }
        if (id==SpaceId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q){drawSpace(q,s->facts);}); return TRUE; }
        if (id==NotesBackId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q) { const RECT r=q->rcItem; HBRUSH b=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground); FillRect(q->hDC,&r,b); DeleteObject(b);
            COLORREF tint,strong; ui::tone(notesLevel(*s),tint,strong); ui::roundRect(q->hDC,r,ui::d(8),tint,ui::highContrast?strong:CLR_NONE); ui::glyph(q->hDC,{r.left+ui::d(8),r.top+ui::d(6),r.left+ui::d(36),r.top+ui::d(30)},ui::toneGlyph(notesLevel(*s)),strong,16); }); return TRUE; }
        if (id==QuestionId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q) { HBRUSH b=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground); FillRect(q->hDC,&q->rcItem,b); DeleteObject(b);
            label(q->hDC,L"If a file already exists",q->rcItem,ui::section,ui::ink); if (!s->facts.existing.empty()) ui::chip(q->hDC,q->rcItem,s->facts.existing,progress_card::Warn); }); return TRUE; }
        return ui::drawButton(l); }
    case WM_TIMER: if (s->canceled && s->canceled()) finish(*s,false); else if (s->counting) showCount(*s); return 0;
    case WM_COMMAND: {
        const int id=LOWORD(w),code=HIWORD(w);
        if (id>=CardId && id<CardId+Policies) { if (code==BN_CLICKED || code==BN_SETFOCUS) if (s->policy!=id-CardId) choosePolicy(*s,id-CardId); return 0; }
        if (code==BN_SETFOCUS || code==BN_KILLFOCUS) return 0; // our buttons report focus too
        if (id==MoreId) { setMore(*s,!s->more); fit(*s); layout(*s); return 0; }
        if (id==CategoryId && code==CBN_SELCHANGE) { s->category=int(SendMessageW(s->category_,CB_GETCURSEL,0,0)); SetWindowTextW(s->hint,s->category>0?L"Only matching files are taken. The numbers above count every file, and folders are still created.":card(s->policy).hint); return 0; }
        if (id==QueueId) finish(*s,true);
        if (id==IDOK && s->facts.beside && (!l || !s->facts.mayStart)) finish(*s,true,s->facts.mayStart && s->facts.startFirst); // Enter takes the suggested one
        else if (id==IDOK || id==IDCANCEL) finish(*s,id==IDOK,s->facts.beside);
        return 0; }
    case WM_CLOSE: finish(*s,false); return 0;
    case WM_DESTROY: ui::clearCards(h); ui::actionBar(h,-1); s->window=nullptr; return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
inline HWND create(HWND owner,State& s) {
    WNDCLASSW c={}; c.lpfnWndProc=proc; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"FixmereTransferReview"; c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)); RegisterClassW(&c);
    HWND h=CreateWindowExW(0,c.lpszClassName,s.facts.moving?L"Fixmere Files - Start move":L"Fixmere Files - Start copy",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN,0,0,100,100,owner,nullptr,c.hInstance,&s);
    if (!h) return nullptr;
    RECT over={}; if (owner) GetWindowRect(owner,&over); const RECT work=workArea(owner?owner:h); if (!owner) over=work; const SIZE size=outerSize(s,work);
    SetWindowPos(h,nullptr,std::clamp<LONG>(over.left+(over.right-over.left-size.cx)/2,work.left,std::max(work.left,work.right-size.cx)),std::clamp<LONG>(over.top+(over.bottom-over.top-size.cy)/2,work.top,std::max(work.top,work.bottom-size.cy)),size.cx,size.cy,SWP_NOZORDER|SWP_NOACTIVATE);
    return h;
}
}
