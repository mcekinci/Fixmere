// Fixmere Uninstaller's window with two made-up programs, in the preview edition: nothing can be removed or restored.
#define FIXMERE_UNINSTALLER_PREVIEW
#include "../src/fixmere_uninstaller.cpp"
#include <cstdio>
static int failures=0,copyQuestions=0,liveEvents=0;static HWND liveWindow=nullptr;static std::wstring question;
#define CHECK(c) do{if(!(c)){++failures;std::printf("FAIL line %d: %s\n",__LINE__,#c);}}while(0)
static void CALLBACK onLive(HWINEVENTHOOK,DWORD,HWND w,LONG,LONG,DWORD,DWORD){++liveEvents;liveWindow=w;}
static void pump(){MSG m;while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
static bool has(const std::wstring& text,const wchar_t* part){return text.find(part)!=std::wstring::npos;}
static std::wstring header(int column){wchar_t text[64]{};LVCOLUMNW c{};c.mask=LVCF_TEXT;c.pszText=text;c.cchTextMax=64;ListView_GetColumn(app.list,column,&c);return text;}
static std::wstring first(){return app.rows.empty()?L"":app.programs[app.rows[0].index].name;}
int main(){
 // Settings and logs of this PC stay out of it: the window sees an empty folder of its own.
 wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
 const auto local=std::wstring(temp)+L"FixmereTest-uninstaller-"+std::to_wstring(GetCurrentProcessId());
 if(!CreateDirectoryW(local.c_str(),nullptr)||!SetEnvironmentVariableW(L"LOCALAPPDATA",local.c_str()))return 2;
 ui::awareness();INITCOMMONCONTROLSEX common{sizeof(common),ICC_LISTVIEW_CLASSES|ICC_STANDARD_CLASSES};InitCommonControlsEx(&common);CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
 ui::taskDialog=[](const TASKDIALOGCONFIG* c,int* pressed,int*,BOOL*)->HRESULT{++copyQuestions;question=c->pszMainInstruction;if(pressed)*pressed=IDCANCEL;return S_OK;};
 app.preview=true;WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=windowProc;cls.lpszClassName=L"Fixmere.UninstallerTest";RegisterClassW(&cls);
 HWND w=CreateWindowExW(WS_EX_CONTROLPARENT,cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,1100,760,nullptr,nullptr,cls.hInstance,nullptr);
 CHECK(w!=nullptr);if(!w)return 1;
 KillTimer(w,1);for(int i=0;i<600&&app.factsLoading;++i){pump();Sleep(20);}CHECK(!app.factsLoading);
 Program zebra,atlas;zebra.name=L"Zebra Editor";zebra.publisher=L"Alpha";zebra.sizeKB=1024;zebra.key=L"Zebra";zebra.uninstall=L"x";atlas.name=L"Atlas";atlas.publisher=L"Omega";atlas.sizeKB=2048;atlas.key=L"Atlas";atlas.uninstall=L"x";
 app.inventory={zebra,atlas};filterInventory();displayRows(false);CHECK(app.rows.size()==2&&first()==L"Atlas");
 // The cards and the banner say what they draw.
 CHECK(has(input(app.summary),L"Installed programs: 2")&&has(input(app.summary),L"Shown by filter: 2")&&has(input(app.summary),L"Ticked for batch: 0"));
 CHECK(has(input(app.banner),L"Read-only preview. Removal and restore"));
 SetWindowTextW(app.search,L"zebra");CHECK(has(input(app.summary),L"Shown by filter: 1"));SetWindowTextW(app.search,L"");
 // The Sort by menu does what the header does: publisher, then size and size again.
 const auto choose=[&](int id){SendMessageW(w,WM_COMMAND,WPARAM(id),0);};
 choose(SortPublisher);CHECK(first()==L"Zebra Editor"&&has(header(Publisher),L"\u25B4")&&header(Name)==L"Program");
 choose(SortSize);const auto one=first();choose(SortSize);CHECK(first()!=one&&has(header(Size),L"\u25BE"));
 NMLISTVIEW click{};click.hdr.hwndFrom=app.list;click.hdr.idFrom=List;click.hdr.code=LVN_COLUMNCLICK;click.iSubItem=Name;
 SendMessageW(w,WM_NOTIFY,List,reinterpret_cast<LPARAM>(&click));CHECK(first()==L"Atlas"&&has(header(Name),L"\u25B4"));
 // Save report without a folder asks before it touches the clipboard.
 const DWORD clip=GetClipboardSequenceNumber();choose(Save);
 CHECK(copyQuestions==1&&question==L"No report folder is set"&&GetClipboardSequenceNumber()==clip&&input(app.status)==L"No report folder is set.");
 // The end of an operation is said, once; an ordinary status line is not.
 const auto hook=SetWinEventHook(0x8019,0x8019,nullptr,onLive,GetCurrentProcessId(),0,WINEVENT_OUTOFCONTEXT);CHECK(hook!=nullptr);
 say(L"Ready.");app.work=Work::Scan;app.busy=true;app.result={};app.result.message=L"Two leftovers found.";app.worker=std::thread([]{});app.ready=true;finishWork();
 for(int i=0;i<100&&!liveEvents;++i){pump();Sleep(10);}
 CHECK(liveEvents==1&&liveWindow==app.status&&input(app.status)==L"Two leftovers found.");
 UnhookWinEvent(hook);
 // Leftovers: Tick all takes every row, says which ones the scan was not sure of, and Untick all takes the ticks away.
 {Match sure{fixmere_uninstaller::Candidate(fixmere_uninstaller::Kind::Folder,L"C:\\Made up\\sure"),L""},unsure{fixmere_uninstaller::Candidate(fixmere_uninstaller::Kind::Folder,L"C:\\Made up\\unsure"),L""};sure.reason=L"The install folder";sure.checked=true;unsure.reason=L"The same name";
 app.work=Work::Scan;app.busy=true;app.result={};app.result.message=L"Choose the leftovers to remove.";app.result.matches={sure,unsure};app.worker=std::thread([]{});app.ready=true;finishWork();
 CHECK(app.page==Page::Review&&countChecked()==1&&input(app.tickAll)==L"Tick all");
 const bool preview=app.preview;app.preview=false;updateActions();CHECK(IsWindowEnabled(app.tickAll));choose(TickAll);CHECK(countChecked()==2&&input(app.tickAll)==L"Untick all"&&app.matches[0].suggested&&!app.matches[1].suggested);
 static std::wstring asked,more;ui::taskDialog=[](const TASKDIALOGCONFIG* c,int* pressed,int*,BOOL*)->HRESULT{asked=c->pszContent?c->pszContent:L"";more=c->pszExpandedInformation?c->pszExpandedInformation:L"";if(pressed)*pressed=IDCANCEL;return S_OK;};
 choose(Delete);CHECK(has(asked,L"2 checked")&&has(asked,L"1 of them")&&has(more,L"The same name")&&!has(more,L"The install folder")&&!app.busy);
 choose(TickAll);CHECK(countChecked()==0&&input(app.tickAll)==L"Tick all"&&!IsWindowEnabled(app.erase));app.preview=preview;choose(Back);CHECK(app.page==Page::Programs);}
 // A control that is disabled while it has the keyboard passes it on.
 ShowWindow(w,SW_SHOWNOACTIVATE);SetActiveWindow(w);SetFocus(app.search);
 if(GetFocus()==app.search){app.busy=true;updateActions();CHECK(!GetFocus());pump();CHECK(GetFocus()&&IsWindowEnabled(GetFocus())&&IsChild(w,GetFocus()));app.busy=false;updateActions();}
 else std::puts("SKIP keyboard focus: the window could not become active");
 for(int i=0;i<600&&app.factsLoading;++i){pump();Sleep(20);}
 DestroyWindow(w);ui::cleanup();
 std::error_code gone;std::filesystem::remove_all(local,gone);
 std::printf(failures?"FAIL: %d\n":"PASS: Fixmere Uninstaller window (made-up programs)\n",failures);return failures?1:0;}
