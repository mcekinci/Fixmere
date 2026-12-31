// Built like tools_ui_test. Times a very large selection and a very large folder in the real code, and checks what the list shows. Nothing is copied.
#include "../src/fixmere.hpp"
#include <cstdio>
#include "../src/app.cpp"
static int failures=0;
static void Check(bool ok,const char* name){std::printf("%s: %s\n",ok?"PASS":"FAIL",name);failures+=!ok;}
static double Since(LARGE_INTEGER from){LARGE_INTEGER now,rate;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&rate);return (now.QuadPart-from.QuadPart)*1000.0/rate.QuadPart;}
static LARGE_INTEGER Now(){LARGE_INTEGER now;QueryPerformanceCounter(&now);return now;}
static unsigned summaries=0;
static LRESULT CALLBACK CountText(HWND h,UINT m,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR){if(m==WM_SETTEXT)++summaries;return DefSubclassProc(h,m,w,l);}
// The real window procedure answers for the list; everything else about the window is left out.
static LRESULT CALLBACK Host(HWND h,UINT m,WPARAM w,LPARAM l){return m==WM_NOTIFY||m>=WM_APP?WindowProc(h,m,w,l):DefWindowProcW(h,m,w,l);}
static void Pump(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
int main(){
    INITCOMMONCONTROLSEX common={sizeof(common),ICC_LISTVIEW_CLASSES|ICC_TAB_CLASSES};InitCommonControlsEx(&common);
    wchar_t temp[MAX_PATH];GetTempPathW(MAX_PATH,temp);
    const std::wstring base=std::wstring(temp)+L"FixmereListSpeed-"+std::to_wstring(GetCurrentProcessId()),from=base+L"\\from",to=base+L"\\to";
    CreateDirectoryW(base.c_str(),nullptr);CreateDirectoryW(from.c_str(),nullptr);CreateDirectoryW(to.c_str(),nullptr);
    std::vector<std::wstring> names;std::vector<wchar_t*> paths;
    for(unsigned i=0;i<4096;++i){names.push_back(from+L"\\photo "+std::to_wstring(i)+L".jpg");HANDLE f=CreateFileW(names.back().c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr);if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);}
    for(auto& name:names)paths.push_back(name.data());
    {
        ShellPaths files{4096,paths.data()};auto start=Now();Job* job=PrepareFileJob(files,to.c_str(),false,true,0);const double took=Since(start);
        std::printf("TIME: preparing 4096 selected files %.0f ms\n",took);
        unsigned count=0;for(auto t=job?job->first:nullptr;t;t=t->next)++count;
        Check(count==4096&&took<1500,"4096 selected files are prepared without a long wait");
        start=Now();DWORD mask=0;for(auto t=job?job->first:nullptr;t;t=t->next)mask|=StorageMaskForPath(t->source)|StorageMaskForPath(t->destination);std::printf("TIME: finding their drives %.0f ms\n",Since(start));FreeJob(job);
    }
    WNDCLASSW c={};c.lpfnWndProc=Host;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"Fixmere.ListSpeed";RegisterClassW(&c);
    HWND host=CreateWindowW(c.lpszClassName,L"",WS_POPUP,0,0,1200,800,nullptr,nullptr,c.hInstance,nullptr);
    app.dpi=96;
    for(Pane& p:app.panes){
        p.list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT|LVS_SHOWSELALWAYS,0,0,900,600,host,nullptr,c.hInstance,nullptr);
        p.summary=CreateWindowW(L"STATIC",L"",WS_CHILD,0,0,900,20,host,nullptr,c.hInstance,nullptr);p.tabCount=1;
        for(int n=0;n<9;++n){LVCOLUMNW column={};column.mask=LVCF_TEXT|LVCF_WIDTH;column.cx=90;column.pszText=const_cast<wchar_t*>(L"x");ListView_InsertColumn(p.list,n,&column);}
    }
    Pane& p=app.panes[0];SetWindowSubclass(p.summary,CountText,1,0);
    DirectoryListing folder;folder.path=from;folder.quiet=true;folder.total=50000;folder.rows.resize(50000);
    for(unsigned i=0;i<50000;++i){auto& row=folder.rows[i];wsprintfW(row.cFileName,L"file %05u.dat",(i*7919)%50000);row.nFileSizeLow=i*1000;row.dwFileAttributes=i%100?FILE_ATTRIBUTE_ARCHIVE:FILE_ATTRIBUTE_DIRECTORY;row.ftLastWriteTime={0,30000000u+i};}
    auto start=Now();ApplyListing(0,folder);double took=Since(start);std::printf("TIME: showing a folder of 50000 items %.0f ms\n",took);Check(p.count==50000&&took<5000,"a folder of 50000 items is shown");
    Pump();summaries=0;start=Now();ListView_SetItemState(p.list,-1,LVIS_SELECTED,LVIS_SELECTED);Pump();std::printf("TIME: select all %.0f ms, %u summary updates\n",Since(start),summaries);
    Check(summaries==1,"select all updates the summary line once");
    auto cell=[&](int row,int column){wchar_t text[200]={};ListView_GetItemText(p.list,row,column,text,200);return std::wstring(text);};
    auto rowOf=[&](const wchar_t* name){return FindSizedRow(p,name);};
    {
        // The rows as the old code wrote them.
        int file=rowOf(folder.rows[1].cFileName),dir=rowOf(folder.rows[0].cFileName);auto entry=GetEntry(p,file);
        SYSTEMTIME st={};wchar_t date[80],time[48];localTime(entry->modified,st);GetDateFormatW(LOCALE_USER_DEFAULT,DATE_SHORTDATE,&st,nullptr,date,80);GetTimeFormatW(LOCALE_USER_DEFAULT,TIME_NOSECONDS,&st,nullptr,time,48);
        Check(cell(file,0)==folder.rows[1].cFileName&&cell(file,1)==L"1.0 KB"&&cell(file,3)==std::wstring(date)+L" "+time&&cell(file,4)==L"File"&&cell(file,5).empty()&&cell(dir,1).empty()&&cell(dir,4)==L"Folder","cells read back with size, date and type");
        ListView_SetItemText(p.list,dir,1,const_cast<wchar_t*>(L"Scanning..."));Check(cell(dir,1)==L"Scanning...","a folder size replaces the empty cell");
    }
    {
        // An optical drive without a disc: This PC never sets its Available cell.
        Pane& pc=app.panes[1];pc.computer=true;auto entry=static_cast<FileEntry*>(Allocate(sizeof(FileEntry)));CopyText(entry->name,260,L"D:\\");entry->attributes=FILE_ATTRIBUTE_DIRECTORY;
        LVITEMW item={};item.mask=LVIF_TEXT|LVIF_PARAM;item.pszText=const_cast<wchar_t*>(L"Optical drive (D:)");item.lParam=reinterpret_cast<LPARAM>(entry);ListView_InsertItem(pc.list,&item);
        ListView_SetItemText(pc.list,0,2,const_cast<wchar_t*>(L"No disc"));ListView_SetItemText(pc.list,0,4,const_cast<wchar_t*>(L"Optical drive"));
        bool empty=true;for(int column:{1,3,8}){wchar_t text[200]=L"?";ListView_GetItemText(pc.list,0,column,text,200);empty&=!*text;}
        Check(empty,"a drive without a disc shows no size and no date");ResetEntries(pc);pc.computer=false;
    }
    WindowProc(host,WM_COMMAND,ID_SORT0+1,0);
    Check(p.sortColumn==1&&p.descending&&cell(0,4)==L"Folder"&&GetEntry(p,500)->size==49999000,"Sort by Size puts the largest file first after the folders");
    WindowProc(host,WM_COMMAND,ID_SORT0+1,0);Check(!p.descending&&GetEntry(p,500)->size==1000,"the same choice again turns the order round");
    WindowProc(host,WM_COMMAND,ID_SORT0+2,0);Check(p.sortColumn==1,"a folder has no Usage order");
    // The update window waits while another window of Files is open.
    {
        std::promise<home_updates::Result> answer;fileCheck=answer.get_future();answer.set_value({});
        EnableWindow(host,FALSE);if(fileCheck.valid())WindowProc(host,WM_TIMER,UpdateTimer,0);
        Check(fileCheck.valid(),"a finished update check stays waiting while the main window is disabled");fileCheck={};EnableWindow(host,TRUE);
    }
    Job job={};app.job=&job;Check(WindowProc(host,WM_QUERYENDSESSION,0,0)==0,"Windows is asked to wait while files are copied");
    app.job=nullptr;archiveDialogActive=true;Check(WindowProc(host,WM_QUERYENDSESSION,0,0)==0,"and while an archive is open");archiveDialogActive=false;Check(WindowProc(host,WM_QUERYENDSESSION,0,0)==1,"without a transfer Windows may end the session");
    // Folders and pages leave through Explorer when Files runs as administrator.
    {
        static std::wstring started;ui::shellRun=[](SHELLEXECUTEINFOW& s){started=s.lpFile;return true;};CopyText(p.path,PATH_LIMIT,from.c_str());app.active=0;
        OpenWindowsUtility(ID_EXPLORER);Check(started==(ui::elevated()?ui::explorerPath():from),"Open in Explorer starts Windows' own Explorer when elevated");
        started.clear();EnableProductionArchives();archiveHooks.openFolder(from);Check(started==(ui::elevated()?ui::explorerPath():from),"the folder of an extracted archive opens the same way");
    }
    // A finished transfer is spoken once, with its result.
    {
        CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);static unsigned spoken=0;
        HWINEVENTHOOK hook=SetWinEventHook(0x8019,0x8019,nullptr,[](HWINEVENTHOOK,DWORD,HWND w,LONG,LONG,DWORD,DWORD){spoken+=w==app.card;},GetCurrentProcessId(),0,WINEVENT_OUTOFCONTEXT);
        for(HWND* w:{&app.card,&app.current,&app.summary,&app.pause})*w=CreateWindowW(L"STATIC",L"",WS_CHILD,0,0,400,20,host,nullptr,c.hInstance,nullptr);
        Job* done=NewJob();done->copied=3;done->zoneLost=2;done->destinationLabel=Duplicate(L"E:\\Stick");done->thread=CreateThread(nullptr,0,CompletedFixtureThread,nullptr,0,nullptr);WaitForSingleObject(done->thread,INFINITE);app.job=done;app.closing=true;
        FinishTransfer(false);Pump();Check(spoken==1,"the end of a transfer is announced once");Check(wcsstr(app.result,L"2 file(s) lost the downloaded"),"the result says which mark the drive could not store");
        UnhookWinEvent(hook);
    }
    ResetEntries(p);DestroyWindow(host);
    for(auto& name:names)DeleteFileW(name.c_str());RemoveDirectoryW(from.c_str());RemoveDirectoryW(to.c_str());RemoveDirectoryW(base.c_str());
    return failures?1:0;
}
