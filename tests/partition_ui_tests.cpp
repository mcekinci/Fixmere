// The Partitions page with made-up disks: no real disk is opened. With an argument it also saves pictures into that folder.
#define UNICODE
#define _UNICODE
#define IMAGE_UI_START_TEST
#define FIXMERE_READ_ONLY_UI
#pragma warning(disable:4505) /* the other pages' test helpers are not used here */
#include "../src/disk_image_clone.cpp"
#include <cassert>
#include <iostream>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")
#undef assert
#define assert(x) do{if(!(x)){std::cerr<<"FAIL line "<<__LINE__<<": " #x "\n";std::exit(1);}}while(0)
using namespace partition;using namespace partition_ui;
static Block block(Kind kind,std::uint64_t mb,std::uint64_t length,const wchar_t* fs=L"",const wchar_t* label=L"",wchar_t letter=0,std::uint64_t used=0){Block b;b.kind=kind;b.start=mb*MiB;b.length=b.fsLength=length*MiB;b.fs=fs;b.label=label;b.letter=letter;b.used=used*MiB;return b;}
static Drive made(unsigned n,const wchar_t* model,const wchar_t* bus,std::uint64_t gb,Style style,std::vector<Block> parts){Drive d;d.number=n;d.model=model;d.bus=bus;d.serial=L"EX-4821";d.identity=model;d.layout=L"1";d.now.bytes=gb*GiB;d.now.style=style;d.now.parts=std::move(parts);return d;}
static std::vector<Drive> disks(){
 auto win=block(Kind::Data,217,466000,L"NTFS",L"",L'C',210000);win.windows=true;auto efi=block(Kind::Efi,1,200,L"FAT32",L"",0,34);efi.startsPc=true;
 auto pc=made(0,L"Example NVMe 512GB",L"NVMe",476,Style::Gpt,{efi,block(Kind::Msr,201,16),win,block(Kind::Recovery,466300,900,L"NTFS",L"",0,810)});pc.now.running=true;
 auto other=block(Kind::Data,217,240000,L"NTFS",L"",L'E',100000);other.holdsWindows=true;
 auto ssd=made(1,L"Example SSD 1TB",L"USB",931,Style::Gpt,{block(Kind::Efi,1,200,L"FAT32",L"",0,40),block(Kind::Msr,201,16),other,block(Kind::Recovery,240300,600,L"NTFS",L"",0,510),block(Kind::Data,241000,300000,L"NTFS",L"Photos",L'F',120000)});
 return {pc,ssd,made(2,L"Example USB stick",L"USB",29,Style::Raw,{})};
}
static std::vector<Drive> current;static std::atomic<int> asked{0};
static LRESULT CALLBACK host(HWND w,UINT m,WPARAM a,LPARAM b){return DefWindowProcW(w,m,a,b);}
static void pump(){MSG m{};while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}}
static void settle(Page& p){for(int i=0;i<500&&p.reading();++i){pump();Sleep(5);}pump();assert(!p.reading());}
static HWND find(Page& p,int id){const HWND w=GetDlgItem(p.view(),id);return w?w:GetDlgItem(p.window(),id);}
static bool seen(Page& p,int id){const HWND w=find(p,id);return w&&(GetWindowLongPtrW(w,GWL_STYLE)&WS_VISIBLE);}
static void press(Page& p,int id){const HWND w=find(p,id);assert(w&&seen(p,id));SendMessageW(GetParent(w),WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),LPARAM(w));pump();if(id==Apply&&!p.working())settle(p);}
static void type(Page& p,int id,const wchar_t* s){SetWindowTextW(find(p,id),s);pump();}
static std::wstring read(Page& p,int id){wchar_t s[512]{};GetWindowTextW(find(p,id),s,512);return s;}
static void key(Page& p,WPARAM k){SendMessageW(find(p,Map),WM_KEYDOWN,k,0);pump();}
static void picture(HWND w,const std::wstring& path){
 RECT r{};GetClientRect(w,&r);HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);const HBITMAP bmp=CreateCompatibleBitmap(screen,r.right,r.bottom);const auto old=SelectObject(dc,bmp);RedrawWindow(w,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);PrintWindow(w,dc,PW_CLIENTONLY|2);SelectObject(dc,old);
 {Gdiplus::Bitmap image(bmp,nullptr);const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};image.Save(path.c_str(),&png);}DeleteObject(bmp);DeleteDC(dc);ReleaseDC(nullptr,screen);
}
int wmain(int count,wchar_t** args){
 {Block a,b;a.length=1;b.length=1000000;const auto w=widths({a,b,a},1000,5,70);assert(w[0]==70&&w[2]==70&&w[0]+w[1]+w[2]==990);assert(widths({},100,5,70).empty()&&widths({a},300,5,70)[0]==300);const auto tight=widths({a,b,a,b},100,5,70);int sum=0;for(int one:tight)sum+=one;assert(sum==85);}
 ui::awareness();CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES|ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&controls);Gdiplus::GdiplusStartupInput start;ULONG_PTR token=0;Gdiplus::GdiplusStartup(&token,&start,nullptr);
 WNDCLASSW c{};c.lpfnWndProc=host;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=L"PartitionHost";RegisterClassW(&c);const HWND w=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,c.lpszClassName,L"",WS_POPUP|WS_CLIPCHILDREN,-6000,-6000,100,100,nullptr,nullptr,c.hInstance,nullptr);ui::init(w);
 current=disks();partition_ui::Hooks hooks;hooks.read=[]{return current;};hooks.letters=[]{return DWORD((1u<<2)|(1u<<4)|(1u<<5));};hooks.reclaimable=[](const Drive&,std::uint64_t){++asked;return 50000*MiB;};
 std::vector<Step> applied;std::wstring appliedTo;static std::atomic<bool> go{false};std::wstring asking,button,told;bool yes=true;Outcome answer;
 hooks.apply=[&](const Drive& d,const std::vector<Step>& s,std::function<bool(std::size_t)> before){applied=s;appliedTo=d.model;before(1);while(!go)Sleep(2);auto o=answer;if(o.ok())o.done=s.size();return o;};
 std::function<void()> meanwhile;hooks.confirm=[&](HWND,const std::wstring& title,const std::wstring& text,const std::wstring&,const wchar_t* ok){asking=title+text;button=ok;if(meanwhile)std::exchange(meanwhile,nullptr)();return yes;};hooks.tell=[&](HWND,const std::wstring& title,const std::wstring& text,bool){told=title+text;};int around=0;hooks.working=[&](bool on){around+=on?1:10;};
 const auto finish=[&](Page& page){go=true;for(int i=0;i<500&&page.working();++i){pump();Sleep(5);}assert(!page.working());go=false;settle(page);};
 Page p;assert(p.create(w,hooks));const auto size=[&](int x,int y){SetWindowPos(w,nullptr,-6000,-6000,ui::d(x),ui::d(y),SWP_NOZORDER|SWP_NOACTIVATE);SetWindowPos(p.window(),nullptr,0,0,ui::d(x),ui::d(y),SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);pump();};ShowWindow(w,SW_SHOWNOACTIVATE);size(844,860);settle(p);
 const std::wstring folder=count>1?std::wstring(args[1])+L"\\":L"";const auto save=[&](const wchar_t* name){if(!folder.empty())picture(p.window(),folder+name);};
 // The running Windows disk: nothing destructive can be planned, and pressing a blocked action does nothing.
 assert(read(p,MapTitle)==L"Disk 0 now"&&read(p,PartTitle).rfind(L"Windows (C:)",0)==0&&!seen(p,Clear)&&!seen(p,Apply));save(L"0.png");save(L"1-now.png");
 for(int i=3;i<6;++i)press(p,Tile+i);assert(p.planOf().empty());
 // Another disk: delete, then grow into the space. The map, the title and the chips follow.
 press(p,DiskCard+1);assert(read(p,PartTitle).rfind(L"Photos (F:)",0)==0);press(p,Tile+4);assert(p.planOf().size()==1&&p.planOf()[0].what==Do::Delete&&read(p,MapTitle)==L"Disk 1 after your changes");
 key(p,VK_END);assert(read(p,PartTitle).rfind(L"Free space",0)==0);press(p,Tile);assert(seen(p,FormTitle)&&seen(p,SizeEdit)&&seen(p,FsBox)&&seen(p,LetterBox)&&!seen(p,Tile));save(L"2-form.png");
 type(p,SizeEdit,L"lots");assert(!IsWindowEnabled(find(p,FormAdd))&&read(p,FormWhy).find(L"not a size")!=std::wstring::npos);type(p,SizeEdit,L"9 TB");assert(!IsWindowEnabled(find(p,FormAdd)));type(p,SizeEdit,L"100 GB");type(p,NameEdit,L"bad*name");assert(!IsWindowEnabled(find(p,FormAdd)));type(p,NameEdit,L"Backup");assert(IsWindowEnabled(find(p,FormAdd)));
 press(p,FormAdd);assert(p.planOf().size()==2&&p.planOf()[1].bytes==100*GiB&&p.planOf()[1].letter==L'D'&&p.planOf()[1].label==L"Backup");
 key(p,VK_HOME);key(p,VK_RIGHT);key(p,VK_RIGHT);assert(read(p,PartTitle).rfind(L"Windows (E:)",0)==0);press(p,Tile+1);for(int i=0;i<400&&!asked;++i){pump();Sleep(5);}for(int i=0;i<100&&read(p,SizeNote).find(L"Asking")!=std::wstring::npos;++i){pump();Sleep(5);}
 assert(asked==1&&read(p,SizeNote)==L"Up to 50000 MB");type(p,SizeEdit,L"60000");assert(!IsWindowEnabled(find(p,FormAdd)));type(p,SizeEdit,L"20 GB");press(p,FormAdd);assert(p.planOf().size()==3);save(L"3-after.png");
 press(p,Toggle);assert(read(p,MapTitle)==L"Disk 1 now");press(p,Toggle);
 // Each disk keeps its own plan. Taking a step out also takes the steps that needed it.
 press(p,DiskCard+2);assert(p.planOf().empty()&&read(p,PartTitle)==L"Empty disk");save(L"4-empty.png");press(p,RowAdd);assert(p.planOf().size()==2&&p.planOf()[1].letter&&p.planOf()[1].letter!=L'E');save(L"5-ready.png");press(p,DiskCard+1);assert(p.planOf().size()==3);
 yes=false;press(p,Apply);assert(applied.empty()&&!p.working()&&button==L"Erase and apply"&&asking.find(L"EX-4821")!=std::wstring::npos&&asking.find(L"Photos (F:)")!=std::wstring::npos&&asking.find(L"117 GB used")!=std::wstring::npos&&asking.find(L"backup")!=std::wstring::npos);yes=true;
 const auto redo=p.planOf();press(p,Apply);for(int i=0;i<200&&applied.empty();++i){pump();Sleep(2);}pump();assert(p.working()&&applied.size()==3&&appliedTo==L"Example SSD 1TB"&&!IsWindowEnabled(p.view())&&around==1);save(L"10-working.png");p.refresh();assert(!p.reading());press(p,Apply);assert(!IsWindowEnabled(find(p,Apply)));finish(p);
 assert(p.planOf().empty()&&told.empty()&&around==11&&IsWindowEnabled(p.view())&&read(p,PlanNote).find(L"Done. 3 changes")!=std::wstring::npos);save(L"11-done.png");
 key(p,VK_END);key(p,VK_LEFT);assert(read(p,PartTitle).rfind(L"Photos (F:)",0)==0);press(p,Tile+4);key(p,VK_END);press(p,Tile);press(p,FormAdd);assert(p.planOf().size()==2);answer.done=1;answer.error=L"It is in use.";press(p,Apply);finish(p);assert(p.planOf().empty()&&told.find(L"not finished")!=std::wstring::npos&&told.find(L"It is in use.")!=std::wstring::npos&&told.find(L"Delete Photos (F:)")!=std::wstring::npos);answer={};
 key(p,VK_END);key(p,VK_LEFT);assert(read(p,PartTitle).rfind(L"Photos (F:)",0)==0);press(p,Tile+4);key(p,VK_END);press(p,Tile);press(p,FormAdd);key(p,VK_HOME);key(p,VK_RIGHT);key(p,VK_RIGHT);press(p,Tile+1);type(p,SizeEdit,L"20 GB");press(p,FormAdd);assert(p.planOf().size()==redo.size());press(p,Chip);assert(p.planOf().size()==1&&p.planOf()[0].what==Do::Shrink);press(p,Clear);assert(p.planOf().empty()&&!seen(p,Apply));
 // A read again keeps the plan, unless that disk changed.
 press(p,Tile+2);type(p,NameEdit,L"Second");press(p,FormAdd);assert(p.planOf().size()==1&&p.planOf()[0].what==Do::Label);p.refresh();settle(p);assert(p.planOf().size()==1&&read(p,MapTitle)==L"Disk 1 after your changes");
 current[1].layout=L"2";p.refresh();settle(p);assert(p.planOf().empty()&&read(p,PlanNote).find(L"changed")!=std::wstring::npos);
 current.erase(current.begin()+1);p.refresh();settle(p);assert(read(p,MapTitle)==L"Disk 0 now");current.clear();p.refresh();settle(p);assert(read(p,MapTitle)==L"Disk");current=disks();current[1].now.blocked=L"This is a dynamic disk. Fixmere does not change those.";p.refresh();settle(p);press(p,DiskCard+1);for(int i=0;i<6;++i)press(p,Tile+i);assert(p.planOf().empty());save(L"6-blocked.png");
 // The review shows what is on the disk now. When the reviewed disk goes away meanwhile, its plan never runs on the disk that takes its place.
 current=disks();current.push_back(made(3,L"Example second stick",L"USB",29,Style::Mbr,{block(Kind::Data,1,20000,L"NTFS",L"Data",L'H',0)}));current.erase(current.begin());p.refresh();settle(p);
 press(p,DiskCard);key(p,VK_END);key(p,VK_LEFT);assert(read(p,PartTitle).rfind(L"Photos (F:)",0)==0);press(p,Tile+4);press(p,DiskCard+2);press(p,Tile+4);assert(p.planOf().size()==1&&p.planOf()[0].what==Do::Delete);
 current[2].now.parts[0].used=300*MiB;yes=false;asking.clear();press(p,Apply);assert(asking.find(L"300 MB used")!=std::wstring::npos);yes=true;
 applied.clear();told.clear();meanwhile=[&]{current.pop_back();p.refresh();settle(p);};press(p,Apply);for(int i=0;i<50;++i){pump();Sleep(2);}assert(applied.empty()&&!p.working()&&told.find(L"Nothing was changed")!=std::wstring::npos&&read(p,MapTitle).rfind(L"Disk 1",0)==0&&p.planOf().size()==1);
 // Small windows, as at 200% scaling: everything can be reached by scrolling and nothing is outside the page.
 current=disks();p.refresh();settle(p);size(716,440);press(p,DiskCard+1);save(L"7-small.png");for(const int id:{int(Tile),Tile+5,int(RowAdd)}){if(!seen(p,id))continue;const HWND b=find(p,id);SendMessageW(p.view(),WM_COMMAND,MAKEWPARAM(id,BN_SETFOCUS),LPARAM(b));pump();RECT r=ui::inParent(b),v{};GetClientRect(p.view(),&v);assert(r.top>=0&&r.bottom<=v.bottom&&r.right<=v.right);}save(L"8-small-scrolled.png");size(560,700);save(L"9-narrow.png");
 // Windows may not shut down during a plan. Closing while the disks are read waits for the answer without blocking the window.
 ShowWindow(p.window(),SW_HIDE);current=disks();go=false;Page& own=partitions;assert(own.create(w,hooks));SetWindowPos(own.window(),nullptr,0,0,ui::d(844),ui::d(700),SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);SetWindowPos(w,nullptr,-6000,-6000,ui::d(844),ui::d(700),SWP_NOZORDER|SWP_NOACTIVATE);settle(own);
 press(own,DiskCard+2);press(own,RowAdd);assert(window(w,WM_QUERYENDSESSION,0,0));press(own,Apply);assert(own.working()&&!window(w,WM_QUERYENDSESSION,0,0));finish(own);assert(window(w,WM_QUERYENDSESSION,0,0)&&!own.closeLater());
 own.refresh();assert(own.closeLater()&&IsWindow(w));for(int i=0;i<500&&IsWindow(w);++i){pump();Sleep(5);}assert(!IsWindow(w));std::cout<<"PASS Partitions page: map, arrows, blocked actions, forms, plan per disk, removed steps, re-reading, review, progress, failure, small windows\n";return 0;
}
