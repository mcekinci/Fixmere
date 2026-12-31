#pragma once
// A small window that only tells something: a painted page that scrolls when it is too long, and Close.
// Permissions and Help use it.
#include "transfer_review.hpp"
namespace info_window {
using transfer_review::label;
// paint draws the page from the given left and top (pixels) at a width in DIP and returns its height in DIP.
struct State { std::wstring title,spoken; int width=640,height=420; std::function<int(HDC,int,int,int)> paint; HWND window=nullptr,page=nullptr,close=nullptr; int content=0,scroll=0,target=0; bool done=false; };
inline int wrapped(HDC dc,const std::wstring& text,RECT r,HFONT font,COLORREF ink) { // height in pixels
    auto old=SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,ink); RECT m=r; m.bottom=m.top; DrawTextW(dc,text.c_str(),-1,&m,DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
    r.bottom=m.bottom; DrawTextW(dc,text.c_str(),-1,&r,DT_WORDBREAK|DT_NOPREFIX); SelectObject(dc,old); return m.bottom-m.top;
}
inline int pageWidth(const State& s) { RECT r={}; GetClientRect(s.page,&r); return MulDiv(r.right,96,int(ui::dpi)); }
inline int pageHeight(const State& s) { RECT r={}; GetClientRect(s.page,&r); return MulDiv(r.bottom,96,int(ui::dpi)); }
inline void scrollTo(State& s,int to) {
    s.scroll=std::clamp(to,0,std::max(0,s.content-pageHeight(s))); SCROLLINFO bar={sizeof(bar),SIF_RANGE|SIF_PAGE|SIF_POS,0,std::max(0,s.content-1),UINT(pageHeight(s)),s.scroll,0};
    SetScrollInfo(s.page,SB_VERT,&bar,TRUE); InvalidateRect(s.page,nullptr,FALSE);
}
inline void measure(State& s) { // twice: a scroll bar that appears makes the page narrower
    for (int i=0;i<2;++i) { HDC dc=GetDC(s.page),memory=CreateCompatibleDC(dc); s.content=s.paint(memory,0,0,pageWidth(s)); DeleteDC(memory); ReleaseDC(s.page,dc); scrollTo(s,s.scroll); }
}
inline void layout(State& s) {
    RECT r={}; GetClientRect(s.window,&r); const int w=MulDiv(r.right,96,int(ui::dpi)),h=MulDiv(r.bottom,96,int(ui::dpi)),foot=h-52;
    ui::actionBar(s.window,foot); ui::place(s.page,20,16,w-40+(s.content>foot-24?12:0),std::max(40,foot-24)); ui::place(s.close,w-20-104,foot+10,104,32); measure(s); InvalidateRect(s.window,nullptr,FALSE);
}
inline LRESULT CALLBACK pageProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (m==WM_NCCREATE) { s=static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s)); }
    if (!s) return DefWindowProcW(h,m,w,l);
    const auto glide=[&](int by) { const int from=GetPropW(h,L"FixmereGlide")?s->target:s->scroll; s->target=std::clamp(from+by,0,std::max(0,s->content-pageHeight(*s)));
        if (!ui::glideOn()) scrollTo(*s,s->target); else { SetPropW(h,L"FixmereGlide",reinterpret_cast<HANDLE>(1)); SetTimer(h,2,10,nullptr); } };
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_GETDLGCODE: return DLGC_WANTARROWS;
    case WM_SETFOCUS: case WM_KILLFOCUS: InvalidateRect(h,nullptr,FALSE); return 0;
    case WM_LBUTTONDOWN: SetFocus(h); return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(h,&ps); RECT r={}; GetClientRect(h,&r); HDC memory=CreateCompatibleDC(dc); HBITMAP bitmap=CreateCompatibleBitmap(dc,std::max<LONG>(1,r.right),std::max<LONG>(1,r.bottom)); auto old=SelectObject(memory,bitmap);
        HBRUSH back=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground); FillRect(memory,&r,back); DeleteObject(back); s->paint(memory,0,-ui::d(s->scroll),pageWidth(*s));
        if (GetFocus()==h && !(SendMessageW(h,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)) { SetTextColor(memory,ui::ink); DrawFocusRect(memory,&r); }
        BitBlt(dc,0,0,r.right,r.bottom,memory,0,0,SRCCOPY); SelectObject(memory,old); DeleteObject(bitmap); DeleteDC(memory); EndPaint(h,&ps); return 0; }
    case WM_MOUSEWHEEL: glide(-GET_WHEEL_DELTA_WPARAM(w)*90/WHEEL_DELTA); return 0;
    case WM_TIMER: scrollTo(*s,ui::glideStep(s->scroll,s->target)); if (s->scroll==s->target) { KillTimer(h,2); RemovePropW(h,L"FixmereGlide"); } return 0;
    case WM_KEYDOWN: { const int page=pageHeight(*s)-40; const int by=w==VK_UP?-40:w==VK_DOWN?40:w==VK_PRIOR?-page:w==VK_NEXT?page:w==VK_HOME?-s->content:w==VK_END?s->content:0; if (by) { glide(by); return 0; } break; }
    case WM_VSCROLL: { SCROLLINFO bar={sizeof(bar),SIF_ALL,0,0,0,0,0}; GetScrollInfo(h,SB_VERT,&bar); int to=s->scroll; switch (LOWORD(w)) { case SB_LINEUP: to-=40; break; case SB_LINEDOWN: to+=40; break; case SB_PAGEUP: to-=int(bar.nPage); break; case SB_PAGEDOWN: to+=int(bar.nPage); break; case SB_THUMBTRACK: to=bar.nTrackPos; break; case SB_TOP: to=0; break; case SB_BOTTOM: to=s->content; break; } s->target=to; scrollTo(*s,to); s->target=s->scroll; return 0; }
    case WM_NCDESTROY: RemovePropW(h,L"FixmereGlide"); break;
    }
    return DefWindowProcW(h,m,w,l);
}
inline LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (m==WM_NCCREATE) { s=static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); s->window=h; SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s)); }
    if (!s) return DefWindowProcW(h,m,w,l);
    LRESULT result=0; if (ui::paintSurface(h,m,result)) return result;
    switch (m) {
    case WM_CREATE: {
        ui::init(h); ui::surface(h); if (HWND logo=GetDlgItem(h,9000)) ShowWindow(logo,SW_HIDE);
        WNDCLASSW c={}; c.lpfnWndProc=pageProc; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"FixmereInfoPage"; c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)); RegisterClassW(&c);
        s->page=CreateWindowExW(0,c.lpszClassName,s->spoken.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_VSCROLL,0,0,1,1,h,nullptr,c.hInstance,s); s->close=ui::button(h,L"Close",IDCANCEL); if (!s->page || !s->close) return -1;
        ui::modern(s->page); ui::named(s->page,s->spoken.c_str()); layout(*s); return 0; }
    case WM_SIZE: if (s->close) layout(*s); return 0;
    case WM_DPICHANGED: ui::changeDpi(h,w,l); layout(*s); return 0;
    case WM_GETMINMAXINFO: { const POINT size=ui::minimumTrack(h,420,260); reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize=size; return 0; }
    case WM_MOUSEWHEEL: return SendMessageW(s->page,m,w,l);
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: return ui::color(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    case WM_DRAWITEM: return ui::drawButton(l);
    case WM_COMMAND: if (HIWORD(w)!=BN_CLICKED || (LOWORD(w)!=IDCANCEL && LOWORD(w)!=IDOK)) return 0; [[fallthrough]];
    case WM_CLOSE: s->done=true; DestroyWindow(h); return 0;
    case WM_DESTROY: ui::actionBar(h,-1); s->window=nullptr; return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
inline HWND create(HWND owner,State& s) {
    WNDCLASSW c={}; c.lpfnWndProc=proc; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"FixmereInfo"; c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)); RegisterClassW(&c);
    HWND h=CreateWindowExW(0,c.lpszClassName,s.title.c_str(),WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN,0,0,100,100,owner,nullptr,c.hInstance,&s);
    if (h) transfer_review::openOver(h,owner,s.width,s.height); return h;
}
inline void box(HDC dc,const RECT& r) { ui::roundRect(dc,r,ui::d(8),ui::white,ui::hairline()); }

// ---- Permissions: what this user may do with one file, as the Windows permissions say ----
struct Access { bool known=false,read=false,change=false,run=false,remove=false; };
inline State permissions(const std::wstring& path,const Access& a) {
    State s; s.title=L"Fixmere Files - Permissions"; s.width=640; s.height=316; const auto slash=path.find_last_of(L'\\'); const std::wstring name=slash==std::wstring::npos||slash+1==path.size()?path:path.substr(slash+1);
    struct One { const wchar_t* name; wchar_t glyph; bool on; }; const std::vector<One> all={{L"Read",0xE890,a.read},{L"Change",0xE70F,a.change},{L"Run",0xE768,a.run},{L"Delete",0xE74D,a.remove}};
    static const wchar_t note[]=L"This is what the Windows permissions say for the account Fixmere runs as. A file can still be locked by another program.";
    s.spoken=L"What you can do with "+name+L". "; for (const auto& o:all) s.spoken+=std::wstring(o.name)+(!a.known?L": could not be checked. ":o.on?L": allowed. ":L": not allowed. "); s.spoken+=note;
    s.paint=[=](HDC dc,int left,int top,int width) {
        const int right=left+ui::d(width),columns=width>=460?4:2,gap=ui::d(10),cell=(right-left-(columns-1)*gap)/columns,high=ui::d(104); int y=top;
        label(dc,L"What you can do with "+name,{left,y,right,y+ui::d(26)},ui::section,ui::ink); label(dc,path,{left,y+ui::d(26),right,y+ui::d(46)},ui::captionFont,ui::muted,DT_PATH_ELLIPSIS|DT_END_ELLIPSIS); y+=ui::d(58);
        for (int i=0;i<4;++i) { const auto& o=all[size_t(i)]; const int x=left+i%columns*(cell+gap),at=y+i/columns*(high+gap); const RECT r={x,at,x+cell,at+high}; box(dc,r);
            ui::glyph(dc,{x+ui::d(12),at+ui::d(10),x+ui::d(36),at+ui::d(36)},o.glyph,ui::highContrast?ui::ink:ui::accent,20); label(dc,o.name,{x+ui::d(12),at+ui::d(40),r.right-ui::d(8),at+ui::d(62)},ui::strong,ui::ink);
            ui::chip(dc,{x+ui::d(12),at+ui::d(66),r.right-ui::d(8),at+ui::d(92)},!a.known?L"Not known":o.on?L"Allowed":L"Not allowed",!a.known?progress_card::Warn:o.on?progress_card::Good:progress_card::Bad,true); }
        y+=(4/columns)*(high+gap)+ui::d(2); y+=wrapped(dc,note,{left,y,right,y},ui::captionFont,ui::muted); return MulDiv(y-top,96,int(ui::dpi))+4; };
    return s;
}

// ---- Help ----
struct Key { const wchar_t* what; const wchar_t* key; };
struct Group { const wchar_t* title; std::vector<Key> keys; };
inline const std::vector<Group>& groups() {
    static const std::vector<Group> all={
        {L"Files",{{L"Copy to the other side",L"F5"},{L"Rename",L"F2"},{L"New folder",L"F7"},{L"Delete",L"Del"},{L"Delete for good",L"Shift+Del"},{L"Properties",L"Alt+Enter"}}},
        {L"Moving around",{{L"Other side",L"F6"},{L"Back, forward",L"Alt+Left, Right"},{L"Folder above",L"Backspace"},{L"Type a path",L"Ctrl+L"},{L"Filter names",L"Ctrl+F"},{L"Open",L"Enter"}}},
        {L"Tabs and view",{{L"New tab",L"Ctrl+T"},{L"Close tab",L"Ctrl+W"},{L"Next tab",L"Ctrl+Tab"},{L"One or two panes",L"Ctrl+Shift+S"},{L"Refresh",L"Ctrl+R"},{L"Add favorite",L"Ctrl+D"}}},
        {L"Clipboard",{{L"Copy",L"Ctrl+C"},{L"Cut",L"Ctrl+X"},{L"Paste",L"Ctrl+V"},{L"Select all",L"Ctrl+A"}}}};
    return all;
}
struct Topic { const wchar_t* title; const wchar_t* text; };
inline const std::vector<Topic>& topics() {
    static const std::vector<Topic> all={
        {L"Copying and moving",L"Before a transfer starts, Fixmere counts the files, checks the free space and shows which files already exist. If a file exists you choose: Skip, Newer only, Overwrite all, Keep both or Keep old as .old. That answer counts for one transfer only.\n\nVerify copied data reads every copy back and compares it, including extra data streams where the drive supports them. If you cancel, finished copies stay and the unfinished one is removed."},
        {L"Drag and drop",L"Drop files from Explorer on a pane to copy them into the open folder, or on a folder in the tree to copy them there. When you drag files out, the other program does the copying."},
        {L"Folder sizes",L"Sizes are counted in the background, however large the folder is. A size followed by dots is still being counted. >= means Windows did not let Fixmere read part of the folder. Links to other folders are not counted."},
        {L"Where things are kept",L"Tabs, filters, favorites and the layout are saved with the Fixmere settings. Transfer history and the list of failed files last until you close Fixmere Files. Transfer logs contain file paths and are saved in %LOCALAPPDATA%\\Fixmere\\Logs when Save transfer log is on."},
        {L"What it does not do",L"Links and encrypted files are skipped. Folder dates are kept, folder permissions are not. Files copied from a CD or DVD can be edited afterwards. Files another program has locked cannot be copied. It is not a complete system backup."}};
    return all;
}
inline State help(const std::wstring& version) {
    State s; s.title=L"Fixmere Files - Help"; s.width=760; s.height=560;
    static const Topic steps[]={{L"1. Open",L"A folder on each side"},{L"2. Select",L"Files, with Ctrl or Shift"},{L"3. Copy A to B",L"Check the overview, then start"}};
    s.spoken=L"Fixmere Files "+version+L". Copy in three steps. "; for (const auto& t:steps) s.spoken+=std::wstring(t.title)+L": "+t.text+L". ";
    for (const auto& g:groups()) { s.spoken+=std::wstring(g.title)+L": "; for (const auto& k:g.keys) s.spoken+=std::wstring(k.what)+L", "+k.key+L". "; } for (const auto& t:topics()) s.spoken+=std::wstring(t.title)+L": "+t.text+L" ";
    s.paint=[version](HDC dc,int left,int top,int width) {
        const int right=left+ui::d(width),gap=ui::d(10),pad=ui::d(14),columns=width>=600?3:width>=400?2:1,cell=(right-left-(columns-1)*gap)/columns,line=ui::d(28); int y=top;
        const RECT head={left,y,right,y+ui::d(30)}; label(dc,L"Copy in three steps",{left,y,right-ui::d(130),y+ui::d(30)},ui::section,ui::ink); ui::chip(dc,head,L"Version "+version,progress_card::Info); y+=ui::d(38);
        const int stepW=(right-left-2*gap)/3; for (int i=0;i<3;++i) { const int x=left+i*(stepW+gap); const RECT r={x,y,x+stepW,y+ui::d(62)}; box(dc,r); label(dc,steps[i].title,{x+pad,y+ui::d(9),r.right-ui::d(6),y+ui::d(31)},ui::strong,ui::ink); label(dc,steps[i].text,{x+pad,y+ui::d(31),r.right-ui::d(6),y+ui::d(51)},ui::captionFont,ui::muted); } y+=ui::d(62)+gap;
        const auto& all=groups();
        for (size_t first=0;first<all.size();) { const size_t last=std::min(all.size(),first+size_t(columns)); const int across=last-first==1?columns:1; size_t most=0; for (size_t i=first;i<last;++i) most=std::max(most,(all[i].keys.size()+size_t(across)-1)/size_t(across)); /* a card alone in its row spreads its keys */ const int high=ui::d(44)+int(most)*line;
            for (size_t i=first;i<last;++i) { const int x=left+int(i-first)*(cell+gap); const RECT r={x,y,last-first==1?right:x+cell,y+high}; box(dc,r); label(dc,all[i].title,{x+pad,y+ui::d(10),r.right-pad,y+ui::d(32)},ui::strong,ui::ink); int n=0;
                for (const auto& k:all[i].keys) { const int kx=x+n%across*(cell+gap),kr=kx+cell-pad,at=y+ui::d(36)+n/across*line; ++n; auto old=SelectObject(dc,ui::captionFont); SIZE size={}; GetTextExtentPoint32W(dc,k.key,int(wcslen(k.key)),&size); SelectObject(dc,old); const RECT key={kr-size.cx-ui::d(14),at+ui::d(3),kr,at+ui::d(25)};
                    ui::roundRect(dc,key,ui::d(4),ui::tintSoft(),ui::rule()); label(dc,k.key,{key.left+ui::d(7),key.top,key.right,key.bottom},ui::captionFont,ui::ink); label(dc,k.what,{kx+pad,at,key.left-ui::d(6),at+line},ui::body,ui::ink); } }
            y+=high+gap; first=last; }
        for (const auto& t:topics()) { HDC trial=CreateCompatibleDC(dc); const int high=ui::d(48)+wrapped(trial,t.text,{left+pad,0,right-pad,0},ui::body,ui::ink); DeleteDC(trial); box(dc,{left,y,right,y+high}); label(dc,t.title,{left+pad,y+ui::d(10),right-pad,y+ui::d(32)},ui::strong,ui::ink); wrapped(dc,t.text,{left+pad,y+ui::d(34),right-pad,0},ui::body,ui::ink); y+=high+gap; }
        return MulDiv(y-top,96,int(ui::dpi)); };
    return s;
}
}
