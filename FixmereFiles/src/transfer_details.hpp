#pragma once
// Transfer details: every file of one transfer log in plain words, the failed ones first. The list of failed files uses it too.
#include "transfer_review.hpp"
namespace transfer_details {
using transfer_review::label;
enum Kind { Note,Done,Skipped,Failed,Kinds };
struct Row { int kind=Note; std::wstring name,what,where,source,destination; }; // source, destination: as in the log, only for a failed file
struct Report { std::vector<Row> rows; int count[Kinds]={}; bool moving=false,canceled=false,finished=false,incomplete=false; std::wstring ended; };
inline const wchar_t* reason(DWORD error) { // nullptr: Windows says it best
    switch (error) { case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: return L"Another program has this file open. Close it, then retry."; case ERROR_ACCESS_DENIED: return L"Windows did not allow access to this file.";
        case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return L"There is not enough space at the destination."; case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return L"The file is no longer there."; case ERROR_FILE_INVALID: return L"The copy does not match the original any more. Retry it."; default: return nullptr; }
}
struct Meaning { const wchar_t* action; int kind; const wchar_t* text; };
inline const Meaning* meaning(const std::wstring& action) {
    static const Meaning all[]={
        {L"COPIED_VERIFIED",Done,L"Copied and checked"},{L"COPIED_UNVERIFIED",Done,L"Copied"},{L"MOVED_BY_RENAME",Done,L"Moved"},
        {L"SKIP_EXISTS",Skipped,L"Skipped, a file with this name was already there"},{L"SKIP_LINK_OR_ENCRYPTED",Skipped,L"Skipped, links and encrypted files are not copied"},{L"SKIP_FILTER",Skipped,L"Skipped, not one of the chosen file types"},
        {L"SKIP_LINK_SUBTREE",Skipped,L"A link. A move leaves links and what they lead to where they are"},{L"SKIP_LINK_FILE",Skipped,L"A link or a special file that a move does not touch or that Files cannot read"},
        {L"SKIP_ENCRYPTED_SUBTREE",Skipped,L"Skipped an encrypted folder and its contents"},{L"SKIP_ENCRYPTED_FILE",Skipped,L"Skipped an EFS-encrypted file; the original remains encrypted"},
        {L"SKIP_LINK_NOWHERE",Skipped,L"A link to something that is not there, so there is nothing to copy"},{L"SKIP_LINK_TOO_WIDE",Skipped,L"A link to a folder that holds this selection or the destination. Copy that folder by itself if you need it"},
        {L"LINK_CONTENTS_COPIED",Note,L"A link. What it leads to was copied in its place"},{L"LINK_RECREATED",Note,L"A link to something in this copy. It now leads to the copied item"},{L"LINK_TO_OWN_FOLDER",Note,L"A link back to a folder it is in. Everything it leads to is in this copy"},
        {L"LINK_NOT_RECREATED",Note,L"A link was not made, but what it leads to is in this copy, here"},{L"LINK_NAME_TAKEN",Note,L"A link was not made because this name was already there"},{L"APP_ALIAS",Note,L"A Windows app shortcut. Windows makes it again when the app is installed"},
        {L"COPIED_WHILE_IN_USE",Note,L"A program was using this file. It was copied as it was at that moment and could not be checked"},{L"COPIED_FROM_SNAPSHOT",Note,L"A program had locked this file. It was copied from a Windows snapshot"},
        {L"CHANGED_SINCE_COUNT",Note,L"Changed after the files were counted. The newer version was copied"},{L"NEW_SINCE_COUNT",Note,L"Appeared after the files were counted, and was copied too"},
        {L"CLOUD_DATA_NOT_LOCAL",Note,L"Cloud file data is not available locally; download it or make it available offline before retrying"},
        {L"SKIP_PRIMARY_MATCH",Note,L"Existing file's main data matched; extra streams were not checked"},
        {L"SKIP_PRIMARY_DIFFERS",Note,L"Existing file's main data differs; it was not overwritten"},
        {L"SKIP_PRIMARY_NOT_CHECKED",Note,L"Existing file's data was not confirmed; it was not overwritten"},
        {L"MANIFEST_RECONCILED",Note,L"All reviewed paths and sizes were accounted for"},
        {L"MANIFEST_INCOMPLETE",Failed,L"The source scan was incomplete; this transfer cannot confirm all source data"},
        {L"MANIFEST_NOT_TRANSFERRED",Note,L"Reviewed item was not transferred"},
        {L"MANIFEST_DESTINATION_MISMATCH",Note,L"Destination no longer matches the reviewed file or folder"},
        {L"CANCELED",Skipped,L"Not copied, the transfer was canceled"},{L"MOVE_SOURCE_REMOVED",Note,L"Original removed after the move"},{L"MOVE_EMPTY_DIRECTORY_REMOVED",Note,L"Empty original folder removed"},{L"DIRECTORY",Note,L"Folder ready"},
        {L"POLICY_OVERWRITE_ALL",Note,L"You chose: Overwrite all"},{L"POLICY_KEEP_BOTH",Note,L"You chose: Keep both"},{L"POLICY_NEWER_ONLY",Note,L"You chose: Newer only"},{L"POLICY_KEEP_OLD",Note,L"You chose: Keep old as .old"},{L"POLICY_SKIP_ALL",Note,L"You chose: Skip"},
        {L"EXISTING_RENAMED_OLD",Note,L"The old file was kept under this name"},{L"EXISTING_KEPT_AS_OLD",Note,L"The old file was kept under this name"},{L"EXISTING_RESTORED",Note,L"The old file was put back"},
        {L"STORAGE_LOST",Failed,L"The drive was disconnected"},{L"TEMPORARY_FILE_LEFT",Note,L"An unfinished file was left here"},{L"DOWNLOAD_MARK_NOT_KEPT",Note,L"Copied, but the mark \"downloaded from the internet\" was lost"},{L"EXTRA_DATA_NOT_KEPT",Note,L"Copied, but extra data was lost: the destination cannot keep it"},
        {L"READONLY_CLEARED_OPTICAL_SOURCE",Note,L"Made editable, it came from a CD or DVD"},{L"DIRECTORY_ATTRIBUTES_NOT_SET",Note,L"Folder copied, but hidden or read-only could not be set"},{L"DIRECTORY_TIMES_NOT_SET",Note,L"Folder copied, but its date could not be set"},
        {L"CONFIRMED_ON_DRIVE",Note,L"The drive confirmed that everything is written"},{L"NOT_CONFIRMED_ON_DRIVE",Note,L"The drive did not confirm that everything is written"}};
    for (const auto& m:all) if (action==m.action) return &m; return nullptr;
}
inline void split(const std::wstring& path,Row& r) { auto end=path.size(); while (end>3 && path[end-1]==L'\\') --end; const auto slash=path.find_last_of(L'\\',end?end-1:0); if (slash==std::wstring::npos || slash+1>=end) { r.name=path; return; } r.name=path.substr(slash+1,end-slash-1); r.where=path.substr(0,slash+1); }
// letters turns the \\?\Volume{...}\ paths of a log into paths people read.
inline Report read(const std::wstring& log,const std::function<std::wstring(const std::wstring&)>& letters) {
    Report out; size_t at=0; int failed=-1;
    while (at<log.size()) {
        size_t end=log.find(L'\n',at); if (end==std::wstring::npos) end=log.size(); std::wstring line=log.substr(at,end-at); at=end+1; if (!line.empty() && line.back()==L'\r') line.pop_back();
        std::vector<std::wstring> part; for (size_t from=0;;) { const size_t tab=line.find(L'\t',from); part.push_back(line.substr(from,tab==std::wstring::npos?tab:tab-from)); if (tab==std::wstring::npos) break; from=tab+1; }
        if (part.size()<3 || part[0].size()!=19 || !iswdigit(part[0][0])) continue; // the heading lines
        out.ended=part[0]; const auto& action=part[1]; const auto& path=part[2];
        if (action.compare(0,3,L"JOB")==0) { out.canceled=action==L"JOB_CANCELED"; out.finished=true; out.incomplete=action==L"JOB_FINISHED_INCOMPLETE"||action==L"JOB_FINISHED_NOT_CONFIRMED"; continue; }
        if (action==L"RETRY_SOURCE") { if (failed>=0) out.rows[size_t(failed)].source=path; continue; }
        if (action==L"RETRY_DESTINATION") { if (failed>=0) { auto& r=out.rows[size_t(failed)]; r.destination=path; r.where+=L"  \u2192  "+letters(path); } continue; }
        if (action.compare(0,4,L"MOVE")==0) out.moving=true;
        Row r; const auto shown=letters(path); split(shown,r); const DWORD error=part.size()>3?DWORD(wcstoul(part[3].c_str(),nullptr,10)):0; const std::wstring said=part.size()>4?part[4]:L"";
        if (action==L"ERROR") { r.kind=Failed; const auto* plain=reason(error); r.what=plain?plain:said.empty()?L"Windows error "+std::to_wstring(error):said; failed=int(out.rows.size()); }
        else if (const auto* m=meaning(action)) { r.kind=m->kind; r.what=m->text; if (!said.empty()) r.what+=L". "+said; }
        else r.what=action+(said.empty()?L"":L": "+said);
        if (r.name.empty()) { r.name=r.what; r.what.clear(); }
        ++out.count[r.kind]; out.rows.push_back(std::move(r));
    }
    return out;
}
inline std::wstring counted(int n,const wchar_t* one,const wchar_t* many) { return std::to_wstring(n)+(n==1?one:many); }
inline std::wstring headline(const Report& r) {
    if (r.count[Failed]) return counted(r.count[Failed],L" item failed",L" items failed");
    if (r.canceled) return L"The transfer was canceled";
    if (r.incomplete || r.count[Skipped]) return L"Transfer incomplete: "+counted(r.count[Done],L" file copied or moved",L" files copied or moved");
    return r.moving?counted(r.count[Done],L" file moved",L" files moved"):counted(r.count[Done],L" file copied",L" files copied");
}
struct State {
    std::wstring title=L"Fixmere Files - Transfer details",headline,about; Report report; bool hasLog=false,canRetry=false,retry=false,done=false; int filter=-1; // filter: a Kind, -1 all
    std::function<void(HWND)> openLog; std::function<void(HWND,const std::wstring&)> copy; std::vector<int> shown;
    HWND window=nullptr,head=nullptr,filters[4]={},list=nullptr,none=nullptr,open=nullptr,again=nullptr,close=nullptr;
};
enum { HeadId=300,FilterId=310,ListId=320,NoneId,OpenId,RetryId };
inline constexpr int FilterKind[]={-1,Done,Skipped,Failed};
inline int tone(int kind) { return kind==Done?progress_card::Good:kind==Skipped?progress_card::Warn:kind==Failed?progress_card::Bad:progress_card::Info; }
inline std::wstring spoken(const Row& r) { return r.name+L". "+(r.what.empty()?L"":r.what+L" ")+r.where; }
inline void drawRow(const DRAWITEMSTRUCT* q,const Row& row,bool last) {
    HDC dc=q->hDC; const RECT r=q->rcItem; HBRUSH back=CreateSolidBrush(ui::white); FillRect(dc,&r,back); DeleteObject(back);
    if ((q->itemState&ODS_SELECTED) && !ui::highContrast) ui::roundRect(dc,{r.left,r.top+ui::d(2),r.right,r.bottom-ui::d(2)},ui::d(6),ui::tintAccent(),CLR_NONE);
    COLORREF tint,strong; ui::tone(tone(row.kind),tint,strong); const int size=ui::d(32),mid=(r.top+r.bottom)/2; const RECT icon={r.left+ui::d(10),mid-size/2,r.left+ui::d(10)+size,mid-size/2+size};
    ui::roundRect(dc,icon,size/2,tint,ui::highContrast?strong:CLR_NONE); ui::glyph(dc,icon,ui::toneGlyph(tone(row.kind)),strong,15);
    const int x=icon.right+ui::d(12),right=r.right-ui::d(10),line=ui::d(19); int y=mid-(row.what.empty()&&row.where.empty()?line:row.what.empty()||row.where.empty()?2*line:3*line)/2;
    label(dc,row.name,{x,y,right,y+line},ui::strong,ui::ink); y+=line; if (!row.what.empty()) { label(dc,row.what,{x,y,right,y+line},ui::body,row.kind==Failed?strong:ui::ink); y+=line; } if (!row.where.empty()) label(dc,row.where,{x,y,right,y+line},ui::captionFont,ui::muted);
    if (!last) { const RECT rule={x,r.bottom-1,right,r.bottom}; HBRUSH b=CreateSolidBrush(ui::hairline()); FillRect(dc,&rule,b); DeleteObject(b); }
    if ((q->itemState&ODS_FOCUS) && !(q->itemState&ODS_NOFOCUSRECT)) { RECT focus=r; InflateRect(&focus,-1,-ui::d(2)); SetTextColor(dc,ui::ink); DrawFocusRect(dc,&focus); }
}
inline void fill(State& s) {
    s.shown.clear(); for (int i=0;i<int(s.report.rows.size());++i) if (s.report.rows[size_t(i)].kind==Failed && (s.filter<0||s.filter==Failed)) s.shown.push_back(i); // failed files come first
    for (int i=0;i<int(s.report.rows.size());++i) { const int kind=s.report.rows[size_t(i)].kind; if (kind!=Failed && (s.filter<0||s.filter==kind)) s.shown.push_back(i); }
    SendMessageW(s.list,WM_SETREDRAW,FALSE,0); SendMessageW(s.list,LB_RESETCONTENT,0,0); SendMessageW(s.list,LB_INITSTORAGE,s.shown.size(),s.shown.size()*240);
    for (int i:s.shown) SendMessageW(s.list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(spoken(s.report.rows[size_t(i)]).c_str()));
    SendMessageW(s.list,WM_SETREDRAW,TRUE,0); InvalidateRect(s.list,nullptr,TRUE); ShowWindow(s.list,s.shown.empty()?SW_HIDE:SW_SHOWNA); ShowWindow(s.none,s.shown.empty()?SW_SHOWNA:SW_HIDE);
    for (int i=0;i<4;++i) { const LONG_PTR style=GetWindowLongPtrW(s.filters[i],GWL_STYLE); SetWindowLongPtrW(s.filters[i],GWL_STYLE,FilterKind[i]==s.filter?style|WS_TABSTOP:style&~LONG_PTR(WS_TABSTOP)); if (FilterKind[i]==s.filter) ui::choose(s.filters,4,i); }
}
inline void layout(State& s) {
    RECT r={}; GetClientRect(s.window,&r); const int w=MulDiv(r.right,96,int(ui::dpi)),h=MulDiv(r.bottom,96,int(ui::dpi)),foot=h-52,in=w-40; ui::clearCards(s.window); ui::actionBar(s.window,foot);
    ui::place(s.head,20,14,in,48); const int each=std::min(130,(in-24)/4); for (int i=0;i<4;++i) ui::place(s.filters[i],20+i*(each+8),70,each,30);
    ui::card(s.window,20,110,in,std::max(40,foot-122)); ui::place(s.list,24,114,in-8,std::max(32,foot-130)); ui::place(s.none,24,114,in-8,std::max(32,foot-130)); SendMessageW(s.list,LB_SETITEMHEIGHT,0,std::min(255,ui::d(68)));
    ui::place(s.open,20,foot+10,140,32); ui::place(s.close,w-20-104,foot+10,104,32); ui::place(s.again,w-20-104-8-132,foot+10,132,32); InvalidateRect(s.window,nullptr,FALSE);
}
inline LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto* s=reinterpret_cast<State*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if (m==WM_NCCREATE) { s=static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams); s->window=h; SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s)); }
    if (!s) return DefWindowProcW(h,m,w,l);
    LRESULT result=0; if (ui::paintSurface(h,m,result)) return result;
    switch (m) {
    case WM_CREATE: {
        ui::init(h); ui::surface(h); if (HWND logo=GetDlgItem(h,9000)) ShowWindow(logo,SW_HIDE); const auto& n=s->report.count;
        const auto painted=[&](int id,const std::wstring& name) { return CreateWindowExW(0,L"STATIC",name.c_str(),WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr); };
        s->head=painted(HeadId,s->headline+L". "+s->about); const std::wstring names[]={L"All "+std::to_wstring(s->report.rows.size()),(s->report.moving?L"Moved ":L"Copied ")+std::to_wstring(n[Done]),L"Skipped "+std::to_wstring(n[Skipped]),L"Failed "+std::to_wstring(n[Failed])};
        for (int i=0;i<4;++i) { s->filters[i]=ui::button(h,names[i].c_str(),FilterId+i); if (!s->filters[i]) return -1; } SetWindowLongPtrW(s->filters[0],GWL_STYLE,GetWindowLongPtrW(s->filters[0],GWL_STYLE)|WS_GROUP);
        s->list=CreateWindowExW(0,L"LISTBOX",L"Files",WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_GROUP|WS_VSCROLL|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT|LBS_NOTIFY|LBS_WANTKEYBOARDINPUT,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(ListId)),GetModuleHandleW(nullptr),nullptr);
        s->none=painted(NoneId,L"Nothing in this list"); s->open=ui::button(h,L"Open log file",OpenId); s->again=ui::button(h,L"Retry failed",RetryId,true); s->close=ui::button(h,L"Close",IDCANCEL); if (!s->head || !s->list || !s->none || !s->open || !s->again || !s->close) return -1;
        ui::modern(s->list); ShowWindow(s->open,s->hasLog?SW_SHOWNA:SW_HIDE); ShowWindow(s->again,s->canRetry?SW_SHOWNA:SW_HIDE); s->filter=n[Failed]?Failed:-1; layout(*s); fill(*s); return 0; }
    case WM_SIZE: if (s->close) layout(*s); return 0;
    case WM_DPICHANGED: ui::changeDpi(h,w,l); layout(*s); return 0;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize=ui::minimumTrack(h,520,320); return 0;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: case WM_CTLCOLORLISTBOX: return ui::color(reinterpret_cast<HDC>(w),reinterpret_cast<HWND>(l));
    case WM_VKEYTOITEM: { const LRESULT at=SendMessageW(s->list,LB_GETCURSEL,0,0); if (LOWORD(w)=='C' && GetKeyState(VK_CONTROL)<0 && s->copy && at>=0 && at<LRESULT(s->shown.size())) { s->copy(h,spoken(s->report.rows[size_t(s->shown[size_t(at)])])); return -2; } return -1; }
    case WM_DRAWITEM: {
        auto* d=reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if (d->CtlID==ListId) { if (d->itemID<s->shown.size()) ui::buffered(d,[&](DRAWITEMSTRUCT* q){drawRow(q,s->report.rows[size_t(s->shown[q->itemID])],q->itemID+1==s->shown.size());}); return TRUE; }
        if (d->CtlID==HeadId || d->CtlID==NoneId) { ui::buffered(d,[&](DRAWITEMSTRUCT* q) { const RECT r=q->rcItem; const bool head=q->CtlID==HeadId; HBRUSH b=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):head?ui::ground:ui::white); FillRect(q->hDC,&r,b); DeleteObject(b);
            if (!head) { label(q->hDC,L"Nothing in this list",{r.left+ui::d(12),r.top+ui::d(8),r.right,r.top+ui::d(34)},ui::body,ui::muted); return; }
            label(q->hDC,s->headline,{r.left,r.top,r.right,r.top+ui::d(28)},ui::section,ui::ink); label(q->hDC,s->about,{r.left,r.top+ui::d(28),r.right,r.top+ui::d(48)},ui::captionFont,ui::muted,DT_PATH_ELLIPSIS|DT_END_ELLIPSIS); }); return TRUE; }
        return ui::drawButton(l); }
    case WM_COMMAND: {
        const int id=LOWORD(w); if (id==ListId || HIWORD(w)!=BN_CLICKED) return 0;
        if (id>=FilterId && id<FilterId+4) { if (s->filter!=FilterKind[id-FilterId]) { s->filter=FilterKind[id-FilterId]; fill(*s); } return 0; }
        if (id==OpenId) { if (s->openLog) s->openLog(h); return 0; }
        if (id==RetryId && s->canRetry) s->retry=true; else if (id!=IDCANCEL) return 0;
        s->done=true; DestroyWindow(h); return 0; }
    case WM_CLOSE: s->done=true; DestroyWindow(h); return 0;
    case WM_DESTROY: ui::clearCards(h); ui::actionBar(h,-1); s->window=nullptr; return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
inline HWND create(HWND owner,State& s) {
    WNDCLASSW c={}; c.lpfnWndProc=proc; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"FixmereTransferLog"; c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512)); RegisterClassW(&c);
    HWND h=CreateWindowExW(0,c.lpszClassName,s.title.c_str(),WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,100,100,owner,nullptr,c.hInstance,&s); if (h) transfer_review::openOver(h,owner,780,540); return h;
}
}
