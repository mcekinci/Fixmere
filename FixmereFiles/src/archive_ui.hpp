#pragma once
#include "archive_engine.hpp"
#include "ui_theme.hpp"
#include "../../src/stay_awake.hpp"
#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <chrono>
#include <algorithm>
#include <shobjidl.h>
#undef small
#undef min
#undef max
#include "transfer_review.hpp"
#include <shlwapi.h>
#undef min
#undef max
#pragma comment(lib,"shlwapi.lib")
#pragma comment(lib,"ole32.lib")
namespace archive_ui {
using archive_engine::Options;using archive_engine::Result;using archive_engine::Status;using archive_engine::Progress;using archive_engine::Phase;
inline void scrub(std::wstring& value);
struct Request {Request()=default;Request(Request&&)=default;Request& operator=(Request&&)=default;Request(const Request&)=delete;Request& operator=(const Request&)=delete;~Request(){scrub(options.password);}bool extract=false,openResult=false;std::vector<std::wstring> sources;std::wstring target;const wchar_t* title=nullptr;archive_engine::Format format=archive_engine::Format::Zip;Options options;};
inline void scrub(std::wstring& value){if(!value.empty())SecureZeroMemory(value.data(),value.size()*sizeof(wchar_t));value.clear();}
inline bool absolute(const std::wstring& value){if(value.empty()||value.find_first_of(L"\r\n")!=std::wstring::npos||value.find(L'\0')!=std::wstring::npos)return false;return (value.size()>2&&((value[0]>=L'A'&&value[0]<=L'Z')||(value[0]>=L'a'&&value[0]<=L'z'))&&value[1]==L':'&&(value[2]==L'\\'||value[2]==L'/'));}
inline std::wstring validate(const Request& r){if(r.sources.empty()||(r.extract&&r.sources.size()!=1))return L"Select exactly one archive to decompress, or one or more files/folders to compress.";for(const auto& source:r.sources)if(!absolute(source))return L"Source paths must use an absolute local drive. Network/UNC paths are not supported.";if(!absolute(r.target))return L"Enter an absolute local-drive output file or destination folder. Network/UNC destinations are not supported.";if(!absolute(r.options.enginePath))return L"The pinned archive engine path is unavailable.";if(r.options.level>9)return L"Compression level must be 0 to 9.";if(!r.extract&&r.options.encryptNames&&(r.format!=archive_engine::Format::SevenZip||r.options.password.empty()))return L"Encrypted names require 7z format and a password.";return L"";}
inline std::wstring plain(const std::wstring& path){return path.compare(0,8,L"\\\\?\\UNC\\")==0?L"\\\\"+path.substr(8):path.compare(0,4,L"\\\\?\\")==0?path.substr(4):path;} /* without the technical start of a long path */
inline std::wstring resultText(const Result& r){const wchar_t* label=r.status==Status::Complete?L"Complete":r.status==Status::Partial?L"Partial result - review details":r.status==Status::Cancelled?L"Canceled":L"Failed";return std::wstring(label)+L"\r\n"+r.message+L"\r\nItems: "+std::to_wstring(r.items)+L" | Skipped: "+std::to_wstring(r.skipped)+(r.output.empty()?L"":L"\r\nOutput: "+plain(r.output));}
inline bool pickDestination(HWND owner,const Request& request,std::wstring& output,std::wstring& error){
 const HRESULT initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);if(FAILED(initialized)){error=L"The native destination picker is unavailable. Enter the path directly.";return false;}
 struct Apartment{~Apartment(){CoUninitialize();}} apartment;IFileDialog* dialog=nullptr;HRESULT hr=request.extract?CoCreateInstance(__uuidof(FileOpenDialog),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)):CoCreateInstance(__uuidof(FileSaveDialog),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog));
 if(FAILED(hr)){error=L"The native destination picker is unavailable. Enter the path directly.";return false;}struct ReleaseDialog{IFileDialog* p;~ReleaseDialog(){p->Release();}} release{dialog};
 DWORD flags=0;dialog->GetOptions(&flags);dialog->SetOptions((flags|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST|(request.extract?FOS_PICKFOLDERS:0))&~FOS_OVERWRITEPROMPT);dialog->SetTitle(request.title?request.title:request.extract?L"Choose extraction destination":L"Choose output archive");if(!request.extract){const bool seven=request.format==archive_engine::Format::SevenZip;COMDLG_FILTERSPEC filter{seven?L"7z archive":L"ZIP archive",seven?L"*.7z":L"*.zip"};dialog->SetFileTypes(1,&filter);dialog->SetDefaultExtension(seven?L"7z":L"zip");}
 const auto slash=request.target.find_last_of(L"\\/");if(slash!=std::wstring::npos){HMODULE shellModule=LoadLibraryExW(L"shell32.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);using CreateItem=HRESULT(WINAPI*)(PCWSTR,IBindCtx*,REFIID,void**);auto create=shellModule?reinterpret_cast<CreateItem>(reinterpret_cast<void*>(GetProcAddress(shellModule,"SHCreateItemFromParsingName"))):nullptr;IShellItem* folder=nullptr;if(create&&SUCCEEDED(create(request.target.substr(0,slash+1).c_str(),nullptr,IID_PPV_ARGS(&folder)))){dialog->SetFolder(folder);folder->Release();}if(shellModule)FreeLibrary(shellModule);dialog->SetFileName(request.target.substr(slash+1).c_str());}
 hr=dialog->Show(owner);if(hr==HRESULT_FROM_WIN32(ERROR_CANCELLED))return false;if(FAILED(hr)){error=L"The destination picker failed. Enter the path directly or retry.";return false;}IShellItem* item=nullptr;if(FAILED(dialog->GetResult(&item))){error=L"The selected destination could not be read. Enter the path directly.";return false;}PWSTR path=nullptr;hr=item->GetDisplayName(SIGDN_FILESYSPATH,&path);item->Release();if(FAILED(hr)||!path){error=L"Choose a filesystem destination, or enter its path directly.";return false;}output=path;CoTaskMemFree(path);return true;
}
struct Hooks {std::function<Result(Request&)> run;std::function<bool(const std::wstring&)> confirm,openFolder;std::function<bool(HWND,const Request&,std::wstring&,std::wstring&)> pick;};
struct Mailbox {std::mutex mutex;Progress progress;std::atomic<bool> cancelled{false};};
struct Controller {
 Hooks hooks;Result result;std::wstring message;bool active=false,finished=false,extract=false,openAfter=false,openFailed=false;std::wstring resultFolder;std::future<Result> work;std::shared_ptr<Mailbox> mailbox;
 bool running()const{return active;}
 bool start(Request& request){if(active)return false;message=validate(request);if(!message.empty())return false;if(!hooks.run){message=L"Archive engine is unavailable. No files were changed.";return false;}
 std::shared_ptr<Request> owned;
 try{auto pending=std::make_shared<Mailbox>();owned=std::make_shared<Request>(std::move(request));scrub(request.options.password);extract=owned->extract;openAfter=owned->openResult;resultFolder=owned->target;
 message=L"Preflight running. Cancel requests a safe stop; wait for the final result.";auto run=hooks.run;work=std::async(std::launch::async,[pending,owned,run](){struct Wipe{Request& request;~Wipe(){scrub(request.options.password);}} wipe{*owned};stay_awake::Scope awake;
 try{owned->options.progress=[pending](const Progress& p){try{std::lock_guard<std::mutex> lock(pending->mutex);pending->progress=p;}catch(...){return false;}return !pending->cancelled.load();};return run(*owned);}catch(...){Result failed;failed.message=L"Archive worker failed. Review the destination before retrying.";return failed;}});
 mailbox=std::move(pending);active=true;finished=false;return true;
 }catch(...){if(owned)request=std::move(*owned);scrub(request.options.password);message=L"Could not start archive work. No operation was launched; retry.";return false;}}
 void cancel(){if(active&&mailbox){mailbox->cancelled=true;message=L"Cancellation requested. Waiting for a safe stopping point and the final result.";}}
 Progress progress(){if(!mailbox)return {};std::lock_guard<std::mutex> lock(mailbox->mutex);return mailbox->progress;}
 bool poll(){if(!active)return false;try{if(work.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)return false;result=work.get();}catch(...){result={};result.message=L"Archive worker failed. Review the destination before retrying.";}active=false;finished=true;message=resultText(result);
 if(extract&&openAfter&&result.status==Status::Complete&&hooks.openFolder){bool opened=false;try{opened=hooks.openFolder(resultFolder);}catch(...){}openFailed=!opened;if(!opened)message+=L"\r\nThe result folder could not be opened. Open the displayed destination manually.";}return true;}
};
enum ControlId {Target=11,Password=14,Encrypt=15,Replace=16,Preserve=17,OpenResult=18,Details=20,WorkCard=21,Browse=23,Route=24,FormatId=30,LevelId=40,CollisionId=50};
struct Dialog {
 Request request;Controller controller;HWND window=nullptr,route=nullptr,targetLabel=nullptr,target=nullptr,browse=nullptr,formatLabel=nullptr,formats[2]={},levelLabel=nullptr,levels[6]={},collisionLabel=nullptr,collisions[4]={},passwordLabel=nullptr,password=nullptr,encrypt=nullptr,replace=nullptr,preserve=nullptr,openResult=nullptr,details=nullptr,card=nullptr,start=nullptr,cancel=nullptr;
 int format=0,level=3,collision=0;bool done=false,started=false,problem=false;progress_card::Card work;std::wstring from,names;
 ~Dialog(){scrub(request.options.password);}
};
inline constexpr unsigned Levels[]={0,1,3,5,7,9};
inline const transfer_review::CardText& formatCard(int i){static const transfer_review::CardText all[]={{L"ZIP",L"Opens on every PC",0xE8B7,L""},{L"7z",L"Smaller, can hide file names",0xF012,L""}};return all[i];}
inline const transfer_review::CardText& collisionCard(int i){static const transfer_review::CardText all[]={{L"Stop",L"Change nothing",0xE71A,L""},{L"Skip",L"Leave what is there",0xE893,L""},{L"Keep both",L"Adds a number",0xE8C8,L""},{L"Overwrite all",L"Asks once more",0xE8AB,L""}};return all[i];}
inline std::wstring text(HWND control){std::wstring value(std::size_t(GetWindowTextLengthW(control)),L'\0');if(!value.empty())GetWindowTextW(control,value.data(),int(value.size()+1));return value;}
inline std::wstring leaf(const std::wstring& path){const auto slash=path.find_last_of(L"\\/");return slash==std::wstring::npos||slash+1==path.size()?path:path.substr(slash+1);}
inline std::wstring sized(unsigned long long bytes){wchar_t text[64]{};StrFormatByteSizeW(LONGLONG(bytes),text,64);return text;}
inline void say(Dialog& s,const std::wstring& message,bool problem=false){s.problem=problem;SetWindowTextW(s.details,message.c_str());InvalidateRect(s.details,nullptr,TRUE);if(problem)ui::announce(s.details,message.c_str());}
inline int contentHeight(const Dialog& s,bool tight){const int block=tight?66:s.request.extract?84:90;return (tight?10+76+6+36+26+6+34+6+44:18+96+12+72+28+10+44+12+52)+block+(s.request.extract?0:tight?54:68);}
inline void layout(Dialog& s){
 RECT r{};GetClientRect(s.window,&r);const int w=MulDiv(r.right,96,int(ui::dpi)),h=MulDiv(r.bottom,96,int(ui::dpi));const bool tight=h+6<contentHeight(s,false),setup=!s.started;const int m=tight?14:20,in=w-2*m,half=(in-56)/2,foot=h-(tight?44:52);int y=tight?10:18;ui::clearCards(s.window);
 const int high=tight?76:96,right=m+in-half;ui::place(s.route,m,y,in-half-2,high);ui::card(s.window,right,y,half,high);const int top=y+(high-68)/2;ui::place(s.targetLabel,right+14,top+5,half-120,18);ui::place(s.browse,right+half-14-84,top,84,28);ui::place(s.target,right+14,top+36,half-28,30);y+=high+(tight?6:12);
 const auto row=[&](HWND* items,int count,int height,int gap){const int each=(in-(count-1)*gap)/count;for(int i=0;i<count;++i)ui::place(items[i],m+i*(each+gap),y,each,height);y+=height+(tight?6:10);};
 const auto heading=[&](HWND label){ui::place(label,m,y,in,20);y+=tight?20:24;};
 const auto shown=[](HWND c,bool on){ShowWindow(c,on?SW_SHOWNA:SW_HIDE);};const bool extract=s.request.extract;
 for(HWND c:{s.formatLabel,s.levelLabel,s.replace,s.formats[0],s.formats[1]})shown(c,setup&&!extract);for(HWND c:s.levels)shown(c,setup&&!extract);for(HWND c:{s.collisionLabel,s.preserve,s.openResult})shown(c,setup&&extract);for(HWND c:s.collisions)shown(c,setup&&extract);
 shown(s.password,setup);shown(s.passwordLabel,setup&&!tight);shown(s.encrypt,setup&&!extract&&s.format==1&&GetWindowTextLengthW(s.password)>0);shown(s.card,s.started);shown(s.start,setup);
 if(setup){
  if(extract){heading(s.collisionLabel);row(s.collisions,4,tight?40:60,8);}else{heading(s.formatLabel);row(s.formats,2,tight?40:60,10);heading(s.levelLabel);row(s.levels,6,tight?28:32,6);}
  if(!tight)heading(s.passwordLabel);ui::cue(s.password,tight?L"Password (optional)":L"Leave empty for no password");ui::place(s.password,m,y,in,tight?30:32);y+=tight?36:44;
  const int column=(in-12)/2;ui::place(extract?s.preserve:s.replace,m,y,column,26);ui::place(extract?s.openResult:s.encrypt,m+column+12,y,column,26);y+=tight?32:38;
 }else{const int height=progress_card::height(s.work,in-32)+28;ui::card(s.window,m,y,in,height);ui::place(s.card,m+16,y+14,in-32,height-28);y+=height+12;}
 ui::place(s.details,m,y,in,std::max(20,foot-y-(tight?4:8)));ui::fitScroll(s.details);ui::actionBar(s.window,foot);ui::place(s.cancel,w-m-104,foot+(tight?6:10),104,32);ui::place(s.start,w-m-104-8-124,foot+(tight?6:10),124,32);InvalidateRect(s.window,nullptr,FALSE);}
inline void enable(Dialog& s){for(HWND c:{s.target,s.browse})EnableWindow(c,!s.started);EnableWindow(s.start,!s.started);SetWindowTextW(s.cancel,s.started&&!s.controller.running()?L"Close":L"Cancel");InvalidateRect(s.cancel,nullptr,FALSE);}
inline void pick(HWND* group,int count,int chosen){ui::choose(group,count,chosen);for(int i=0;i<count;++i){const LONG_PTR style=GetWindowLongPtrW(group[i],GWL_STYLE);SetWindowLongPtrW(group[i],GWL_STYLE,i==chosen?style|WS_TABSTOP:style&~LONG_PTR(WS_TABSTOP));}} // one Tab stop, the arrow keys move inside the group
inline void chooseFormat(Dialog& s,int format){s.format=format;pick(s.formats,2,format);auto path=text(s.target);const auto dot=path.find_last_of(L'.');if(dot!=std::wstring::npos&&(!_wcsicmp(path.c_str()+dot,L".zip")||!_wcsicmp(path.c_str()+dot,L".7z"))){path.resize(dot);path+=format?L".7z":L".zip";SetWindowTextW(s.target,path.c_str());}layout(s);}
inline void drawRoute(const DRAWITEMSTRUCT* q,const Dialog& s){
 HDC dc=q->hDC;const RECT r=q->rcItem;HBRUSH ground=CreateSolidBrush(ui::highContrast?GetSysColor(COLOR_WINDOW):ui::ground);FillRect(dc,&r,ground);DeleteObject(ground);
 const RECT box{r.left,r.top,r.right-ui::d(54),r.bottom};ui::roundRect(dc,box,ui::d(8),ui::white,ui::hairline());const int size=ui::d(36),mid=(r.top+r.bottom)/2,line=ui::d(20);const RECT icon{box.left+ui::d(14),mid-size/2,box.left+ui::d(14)+size,mid-size/2+size};
 ui::roundRect(dc,icon,ui::d(10),ui::highContrast?GetSysColor(COLOR_WINDOW):RGB(253,244,226),ui::highContrast?ui::ink:CLR_NONE);ui::glyph(dc,icon,s.request.extract?0xF012:0xE8B7,ui::highContrast?ui::ink:RGB(178,120,20),18);
 const int x=icon.right+ui::d(12),end=box.right-ui::d(10);int y=mid-3*line/2;transfer_review::label(dc,s.request.extract?L"Archive":L"Selected",{x,y,end,y+line},ui::captionFont,ui::muted);y+=line;transfer_review::label(dc,s.from,{x,y,end,y+line},ui::strong,ui::ink);y+=line;transfer_review::label(dc,s.names,{x,y,end,y+line},ui::captionFont,ui::muted,DT_PATH_ELLIPSIS|DT_END_ELLIPSIS);
 const int cx=(box.right+r.right)/2,dot=ui::d(17);const RECT circle{cx-dot,mid-dot,cx+dot,mid+dot};ui::roundRect(dc,circle,dot,ui::accent,CLR_NONE);ui::glyph(dc,circle,0xE72A,ui::highContrast?GetSysColor(COLOR_HIGHLIGHTTEXT):RGB(255,255,255),14);}
inline bool create(Dialog& s){
 HWND h=s.window;const HINSTANCE instance=GetModuleHandleW(nullptr);ui::init(h);ui::surface(h);if(HWND logo=GetDlgItem(h,9000))ShowWindow(logo,SW_HIDE);const bool extract=s.request.extract;const auto& sources=s.request.sources;
 s.from=sources.size()==1?leaf(sources[0]):std::to_wstring(sources.size())+L" items";if(sources.size()==1)s.names=sources[0].substr(0,sources[0].size()-s.from.size());else for(size_t i=0;i<sources.size()&&s.names.size()<300;++i)s.names+=(i?L", ":L"")+leaf(sources[i]);
 const auto painted=[&](int id,const std::wstring& name){return CreateWindowExW(0,L"STATIC",name.c_str(),WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),instance,nullptr);};
 const auto edit=[&](int id,const wchar_t* value,DWORD style,const wchar_t* name){HWND c=CreateWindowExW(0,L"EDIT",value,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),instance,nullptr);SendMessageW(c,WM_SETFONT,WPARAM(ui::body),FALSE);ui::named(c,name);return c;};
 const auto toggle=[&](int id,const wchar_t* name,bool on){HWND c=CreateWindowExW(0,L"BUTTON",name,WS_CHILD|WS_TABSTOP|WS_GROUP|BS_AUTOCHECKBOX,0,0,1,1,h,reinterpret_cast<HMENU>(INT_PTR(id)),instance,nullptr);SendMessageW(c,WM_SETFONT,WPARAM(ui::body),FALSE);ui::toggle(c);SendMessageW(c,BM_SETCHECK,on?BST_CHECKED:BST_UNCHECKED,0);return c;};
 const auto group=[](HWND c){SetWindowLongPtrW(c,GWL_STYLE,GetWindowLongPtrW(c,GWL_STYLE)|WS_GROUP);};
 s.route=painted(Route,(extract?L"Archive: ":L"Selected: ")+s.from+L". "+s.names);s.targetLabel=ui::text(h,extract?L"Into folder":L"New archive",0,ui::captionFont);ui::secondary(s.targetLabel);
 s.target=edit(Target,s.request.target.c_str(),ES_AUTOHSCROLL,extract?L"Into folder":L"New archive");SendMessageW(s.target,EM_SETLIMITTEXT,32767,0);ui::field(s.target);s.browse=ui::button(h,L"Change...",Browse);
 s.formatLabel=ui::text(h,L"Format",0,ui::strong);for(int i=0;i<2;++i)s.formats[i]=ui::button(h,(std::wstring(formatCard(i).title)+L", "+formatCard(i).about).c_str(),FormatId+i);
 s.levelLabel=ui::text(h,L"Compression",0,ui::strong);{const wchar_t* names[]={L"Store",L"Fastest",L"Fast",L"Normal",L"Maximum",L"Ultra"};for(int i=0;i<6;++i)s.levels[i]=ui::button(h,names[i],LevelId+i);}
 s.collisionLabel=ui::text(h,L"If a file already exists",0,ui::strong);for(int i=0;i<4;++i)s.collisions[i]=ui::button(h,(std::wstring(collisionCard(i).title)+L", "+collisionCard(i).about).c_str(),CollisionId+i);
 s.passwordLabel=ui::text(h,extract?L"Password (if the archive has one)":L"Password (optional)",0,ui::strong);s.password=edit(Password,L"",ES_PASSWORD|ES_AUTOHSCROLL|WS_GROUP,L"Password");SendMessageW(s.password,EM_SETLIMITTEXT,4096,0);ui::field(s.password);
 s.replace=toggle(Replace,L"Replace an archive with this name",false);s.encrypt=toggle(Encrypt,L"Hide the file names too",false);s.preserve=toggle(Preserve,L"Keep the original dates",true);s.openResult=toggle(OpenResult,L"Open the folder when done",false);
 s.card=painted(WorkCard,L"");s.details=edit(Details,extract?L"Opens ZIP, 7z, TAR, GZip, BZip2, XZ and RAR. A .tar.gz gives the .tar first. Links and unsafe paths are refused, and nothing that comes out is started.":L"Your files are only read. The new archive cannot be saved inside a folder you are compressing.",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_GROUP,L"Information");SendMessageW(s.details,EM_SETLIMITTEXT,1048576,0);SendMessageW(s.details,WM_SETFONT,WPARAM(ui::captionFont),FALSE);ui::autoScroll(s.details);
 s.start=ui::button(h,extract?L"Decompress":L"Compress",IDOK,true);s.cancel=ui::button(h,L"Cancel",IDCANCEL);
 for(HWND c:{s.route,s.targetLabel,s.target,s.browse,s.formats[0],s.formats[1],s.levels[5],s.collisions[3],s.password,s.replace,s.encrypt,s.preserve,s.openResult,s.card,s.details,s.start,s.cancel})if(!c)return false;for(HWND c:{s.formats[0],s.levels[0],s.collisions[0],s.start})group(c);
 pick(s.formats,2,s.format);pick(s.levels,6,s.level);pick(s.collisions,4,s.collision);layout(s);enable(s);SetTimer(h,1,80,nullptr);return true;}
inline void showWork(Dialog& s,const std::wstring& title,const std::wstring& detail){s.work.title=title;s.work.detail=detail;const auto line=progress_card::summary(s.work);SetWindowTextW(s.card,line.c_str());InvalidateRect(s.card,nullptr,FALSE);}
inline void start(Dialog& s){if(s.started)return;try{auto& o=s.request.options;s.request.target=text(s.target);o.password=text(s.password);const auto on=[](HWND c){return SendMessageW(c,BM_GETCHECK,0,0)==BST_CHECKED;};
 s.request.format=s.format?archive_engine::Format::SevenZip:archive_engine::Format::Zip;o.level=Levels[s.level];o.encryptNames=!s.request.extract&&s.format==1&&!o.password.empty()&&on(s.encrypt);o.replaceOutput=on(s.replace);o.preserveModified=on(s.preserve);s.request.openResult=on(s.openResult);
 const archive_engine::Collision policies[]={archive_engine::Collision::Fail,archive_engine::Collision::Skip,archive_engine::Collision::Rename,archive_engine::Collision::Replace};o.collision=policies[s.collision];
 auto problem=validate(s.request);if(problem.empty()&&!s.request.extract&&!o.replaceOutput&&GetFileAttributesW(s.request.target.c_str())!=INVALID_FILE_ATTRIBUTES)problem=L"There is already a file with this name. Choose another name, or turn on \"Replace an archive with this name\".";
 if(!problem.empty()){say(s,problem,true);scrub(o.password);return;}
 if((!s.request.extract&&o.replaceOutput)||(s.request.extract&&o.collision==archive_engine::Collision::Replace)){const auto warning=(s.request.extract?L"Files with the same name in this folder are replaced:\r\n":L"An archive with this name is replaced:\r\n")+s.request.target+L"\r\n\r\nTheir old content is gone. Continue?";if(!s.controller.hooks.confirm||!s.controller.hooks.confirm(warning)){scrub(o.password);return;}}
 const bool started=s.controller.start(s.request);SetWindowTextW(s.password,L"");scrub(o.password);if(!started){say(s,s.controller.message,true);return;}
 s.started=true;s.work={};s.work.indeterminate=true;s.work.figures={{L"Done",L"-"},{L"Total",L"-"}};showWork(s,L"Checking the files",L"");say(s,L"You can cancel at any time.");enable(s);{RECT r{};GetWindowRect(s.window,&r);SetWindowPos(s.window,nullptr,0,0,r.right-r.left,std::min<LONG>(r.bottom-r.top,ui::d(400)),SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);} /* the options are gone: no empty space */
 layout(s);SetFocus(s.cancel);
 }catch(...){scrub(s.request.options.password);SetWindowTextW(s.password,L"");say(s,L"The work could not be prepared. Nothing was started; try again.",true);}}
inline void tick(Dialog& s){
 if(s.controller.poll()){const auto& r=s.controller.result;s.work.indeterminate=false;s.work.permille=r.status==Status::Complete?1000:-1;s.work.tone=r.status==Status::Complete?progress_card::Good:r.status==Status::Failed?progress_card::Bad:progress_card::Warn;
  s.work.figures={{L"Items",std::to_wstring(r.items)},{L"Skipped",std::to_wstring(r.skipped)}};showWork(s,r.status==Status::Complete?L"Finished":r.status==Status::Partial?L"Partly finished":r.status==Status::Cancelled?L"Canceled":L"Failed",plain(r.output));
  auto message=r.message;if(s.controller.openFailed)message+=L"\r\nThe folder could not be opened. Open it yourself: "+s.controller.resultFolder;say(s,message,r.status==Status::Failed);ui::announce(s.card,(s.work.title+L". "+message).c_str());enable(s);layout(s);return;}
 if(!s.controller.running())return;const auto p=s.controller.progress();if(s.controller.mailbox->cancelled){say(s,L"Stopping. Fixmere waits for a safe point.");}
 s.work.indeterminate=!p.total;s.work.permille=p.total?int((std::min)(1000.0L,1000.0L*p.completed/p.total)):-1;s.work.sweep=(s.work.sweep+16)%1000;s.work.figures[0].value=p.total?sized(p.completed):L"-";s.work.figures[1].value=p.total?sized(p.total):L"-";
 showWork(s,p.phase==Phase::Preflight?L"Checking the files":p.phase==Phase::Compressing?L"Compressing":p.phase==Phase::Extracting?L"Decompressing":L"Finishing",plain(p.current));}
inline LRESULT CALLBACK proc(HWND window,UINT message,WPARAM w,LPARAM l){auto s=reinterpret_cast<Dialog*>(GetWindowLongPtrW(window,GWLP_USERDATA));if(message==WM_NCCREATE){s=static_cast<Dialog*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);s->window=window;SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(s));}if(!s)return DefWindowProcW(window,message,w,l);
 LRESULT result=0;if(ui::paintSurface(window,message,result))return result;
 try{switch(message){case WM_CREATE:return create(*s)?0:-1;case WM_SIZE:if(s->cancel)layout(*s);return 0;
 case WM_GETMINMAXINFO:if(!s->cancel)break;reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize=ui::minimumTrack(window,640,s->started?280:contentHeight(*s,true)+40);return 0;
 case WM_DPICHANGED:ui::changeDpi(window,w,l);SendMessageW(s->details,WM_SETFONT,WPARAM(ui::captionFont),FALSE);layout(*s);return 0;
 case WM_NOTIFY:if(ui::customDraw(l,result))return result;break;
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORBTN:{const LRESULT brush=ui::color(HDC(w),HWND(l));if(HWND(l)==s->details){COLORREF tint,bad;ui::tone(progress_card::Bad,tint,bad);SetTextColor(HDC(w),s->problem?bad:ui::muted);}return brush;}
 case WM_DRAWITEM:{auto draw=reinterpret_cast<DRAWITEMSTRUCT*>(l);const int id=int(draw->CtlID);
  if(id==Route){ui::buffered(draw,[&](DRAWITEMSTRUCT* q){drawRoute(q,*s);});return TRUE;}if(id==WorkCard){ui::buffered(draw,[&](DRAWITEMSTRUCT* q){progress_card::draw(q->hDC,q->rcItem,s->work,ui::progressStyle());});return TRUE;}
  if(id>=FormatId&&id<FormatId+2){ui::buffered(draw,[&](DRAWITEMSTRUCT* q){transfer_review::drawChoice(q,formatCard(id-FormatId),s->format==id-FormatId);});return TRUE;}
  if(id>=CollisionId&&id<CollisionId+4){ui::buffered(draw,[&](DRAWITEMSTRUCT* q){transfer_review::drawChoice(q,collisionCard(id-CollisionId),s->collision==id-CollisionId);});return TRUE;}return ui::drawButton(l);}
 case WM_TIMER:if(w==1)tick(*s);return 0;
 case WM_COMMAND:{const int id=LOWORD(w),code=HIWORD(w);const bool choice=code==BN_CLICKED||code==BN_SETFOCUS;
  if(id>=FormatId&&id<FormatId+2){if(choice&&s->format!=id-FormatId)chooseFormat(*s,id-FormatId);return 0;}if(id>=LevelId&&id<LevelId+6){if(choice&&s->level!=id-LevelId)pick(s->levels,6,s->level=id-LevelId);return 0;}if(id>=CollisionId&&id<CollisionId+4){if(choice&&s->collision!=id-CollisionId)pick(s->collisions,4,s->collision=id-CollisionId);return 0;}
  if(id==Password&&code==EN_CHANGE){if(s->cancel&&!s->started&&s->format==1&&(GetWindowTextLengthW(s->password)>0)!=((GetWindowLongW(s->encrypt,GWL_STYLE)&WS_VISIBLE)!=0))layout(*s);return 0;}if(code!=BN_CLICKED)return 0;
  if(id==Browse){if(s->started)return 0;std::wstring selected,error;s->request.target=text(s->target);s->request.format=s->format?archive_engine::Format::SevenZip:archive_engine::Format::Zip;if(!s->controller.hooks.pick)error=L"The folder window is not available here. Type the path instead.";else if(s->controller.hooks.pick(window,s->request,selected,error))SetWindowTextW(s->target,selected.c_str());if(!error.empty())say(*s,error,true);return 0;}
  if(id==IDOK){start(*s);return 0;}if(id!=IDCANCEL)return 0;}[[fallthrough]];
 case WM_CLOSE:if(s->controller.running()){s->controller.cancel();say(*s,L"Stopping. Fixmere waits for a safe point.");return 0;}s->done=true;DestroyWindow(window);return 0;
 case WM_DESTROY:KillTimer(window,1);SetWindowTextW(s->password,L"");scrub(s->request.options.password);ui::clearCards(window);ui::actionBar(window,-1);return 0;}}catch(...){SetWindowTextW(s->details,L"This window could not update. Cancel the work and wait for the result before closing it.");}return DefWindowProcW(window,message,w,l);}
inline HWND createWindow(Dialog& s,HWND owner,HINSTANCE instance){WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=proc;cls.lpszClassName=L"FixmereArchiveDialog";cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);if(!RegisterClassW(&cls)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
 HWND window=CreateWindowExW(0,cls.lpszClassName,s.request.extract?L"Fixmere Files - Decompress":L"Fixmere Files - Compress",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_THICKFRAME|WS_CLIPCHILDREN,0,0,100,100,owner,nullptr,instance,&s);if(window)transfer_review::openOver(window,owner,700,contentHeight(s,false)+8);return window;}
inline Result show(HWND owner,HINSTANCE instance,Request request,const Hooks& hooks){Dialog s;s.request=std::move(request);scrub(request.options.password);s.controller.hooks=hooks;HWND window=createWindow(s,owner,instance);if(!window){Result r;r.message=L"Archive options could not be opened. No work was launched.";return r;}EnableWindow(owner,FALSE);ShowWindow(window,SW_SHOW);SetFocus(s.start);MSG message{};
 while(!s.done){const int got=GetMessageW(&message,nullptr,0,0);if(got<=0){if(got==0)PostQuitMessage(int(message.wParam));s.controller.cancel();if(s.controller.running()){s.controller.work.wait();s.controller.poll();}break;}
  const int id=message.message==WM_KEYDOWN&&message.wParam==VK_RETURN&&GetParent(message.hwnd)==window?GetDlgCtrlID(message.hwnd):0;if(id>=FormatId&&id<CollisionId+4){SendMessageW(window,WM_COMMAND,IDOK,0);continue;} /* Enter on a choice accepts the window */
  if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}}
 if(IsWindow(window))DestroyWindow(window);EnableWindow(owner,TRUE);SetActiveWindow(owner);if(!s.controller.finished){Result r;r.status=Status::Cancelled;r.message=L"Canceled. Nothing was changed.";return r;}return s.controller.result;}
}
