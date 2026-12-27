#include "imaging_ui_inert.hpp"
#include <fstream>
#include <functional>
static int mbCalls=0,fontsMade=0,askCalls=0,askDefault=0,askAnswer=IDCANCEL;static std::wstring askTitle,askInstruction; /* B1: stock message boxes and per-paint fonts are counted; dialogs go through the house seam */
static int WINAPI countedBox(HWND,LPCWSTR,LPCWSTR,UINT){++mbCalls;return IDNO;}
static HFONT WINAPI countedFont(int h,int w,int e,int o,int weight,DWORD i,DWORD u,DWORD s,DWORD cs,DWORD op,DWORD cp,DWORD q,DWORD pf,LPCWSTR face){++fontsMade;return CreateFontW(h,w,e,o,weight,i,u,s,cs,op,cp,q,pf,face);}
static HRESULT WINAPI fakeDialog(const TASKDIALOGCONFIG*c,int*pressed,int*,BOOL*){++askCalls;askTitle=c->pszWindowTitle?c->pszWindowTitle:L"";askInstruction=c->pszMainInstruction?c->pszMainInstruction:L"";askDefault=c->nDefaultButton;*pressed=askAnswer;return S_OK;}
#define MessageBoxW countedBox
#define CreateFontW countedFont
#define IMAGE_UI_START_TEST
#define FIXMERE_READ_ONLY_UI
#undef CoCreateInstance /* only the screen-reader names of ui_radio.hpp are real; the program itself still gets no COM */
#include "../src/ui_radio.hpp"
#pragma comment(lib,"oleaut32.lib")
#define CoCreateInstance image_ui_inert::noCom
#include "../src/disk_image_clone.cpp"
#include <oleacc.h>
#pragma comment(lib,"oleacc.lib")
#include <iostream>
static void requireUi(bool value,const char*why){if(!value)throw std::runtime_error(why);}
static RECT rectIn(HWND w,HWND c){RECT r{};GetWindowRect(c,&r);MapWindowPoints(nullptr,w,reinterpret_cast<POINT*>(&r),2);return r;}
static void labelFits(HWND c){RECT r{};GetClientRect(c,&r);auto label=text(c);HDC dc=GetDC(c);auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(c,WM_GETFONT,0,0)));SIZE size{};GetTextExtentPoint32W(dc,label.c_str(),int(label.size()),&size);SelectObject(dc,old);ReleaseDC(c,dc);requireUi(size.cx+ui::d(47)<=r.right,"option label must fit without ellipsis");}
int main(){if(modeFromName(L"capture",4)!=1||modeFromName(L"Verify",1)!=2||modeFromName(L"clone",1)!=3||modeFromName(L"RESTORE",1)!=4||modeFromName(L"copy",1)!=1||modeFromName(L"",3)!=3){std::cout<<"FAIL: Fixmere Disk --mode names\n";return 1;} // Home's card links
 const auto fixtureRoot=image_ui_inert::prepare();namingFolder=(fixtureRoot/L"Images").wstring();catalogue::testFile()=(fixtureRoot/L"catalogue.bin").wstring();readHardware=+[]{return std::vector<physical::Disk>{};};keepAwake=image_ui_inert::noAwake;ui::taskDialog=fakeDialog;try{readHardware=+[]{return std::vector<physical::Disk>{};};imageFoldersKey=L"Software\\Fixmere\\ImagingSmallScreenTests";bench_log::key()=L"Software\\Fixmere\\ImagingSmallScreenTests";
 INITCOMMONCONTROLSEX common{sizeof(common),ICC_PROGRESS_CLASS};InitCommonControlsEx(&common);WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=window;cls.lpszClassName=L"FixmereImagingSmallScreenFixture";RegisterClassW(&cls);
 auto host=CreateWindowW(cls.lpszClassName,L"Fixture",WS_POPUP|WS_VSCROLL,0,0,900,640,nullptr,nullptr,cls.hInstance,nullptr);requireUi(host!=nullptr,"create imaging fixture");
 for(UINT scale:{96u,144u}){RECT bounds{0,0,1350,900};SendMessageW(host,WM_DPICHANGED,MAKELONG(scale,scale),LPARAM(&bounds));SetWindowPos(host,nullptr,0,0,ui::d(900),ui::d(480),SWP_NOZORDER|SWP_NOMOVE);{int cx=0,cy=0;HIMAGELIST icons=ListView_GetImageList(imagesList,LVSIL_SMALL);requireUi(icons&&ImageList_GetIconSize(icons,&cx,&cy)&&cx==ui::d(16)&&cy==ui::d(16),"image list icons follow the DPI");}
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);
  physical::Disk choice;choice.state.bytes=64ull<<30;choice.rawReadable=true;
  hardwareDisks={choice};SendMessageW(diskCombo,CB_ADDSTRING,0,LPARAM(L"Fixture"));SendMessageW(diskCombo,CB_SETCURSEL,0,0);
  imageLayout(host);const auto liveComment=rectIn(host,commentBox);
  hardwareDisks[0].state.offline=true;imageLayout(host);
  const auto offlineComment=rectIn(host,commentBox);
  requireUi(!(GetWindowLongPtrW(intelligentBox,GWL_STYLE)&WS_VISIBLE)&&offlineComment.left<liveComment.left,
   "the offline comment field fills the space left by the hidden switch");
  hardwareDisks[0].state.offline=false;imageLayout(host);
  requireUi((GetWindowLongPtrW(intelligentBox,GWL_STYLE)&WS_VISIBLE)!=0,"the live switch returns at compact sizes");
  hardwareDisks.clear();SendMessageW(diskCombo,CB_RESETCONTENT,0,0);
  status(toneGood,L"Ready to capture");imageLayout(host);
  const RECT compact=rectIn(host,banner),map=rectIn(host,layoutTop);
  requireUi(compact.bottom-compact.top==ui::d(28)&&map.top>=compact.bottom,"the ready strip is compact with the disk map below it");
  status(toneWarn,L"Source unavailable",L"This disk could not be read.");imageLayout(host);
  requireUi(rectIn(host,banner).bottom-rectIn(host,banner).top>=ui::d(84),"a warning still has room for its details");
  for(int operationId:{121,123,124,122}){SendMessageW(host,WM_COMMAND,MAKEWPARAM(operationId,BN_CLICKED),0);if(operationId==124){SetWindowTextW(sourceBox,(fixtureRoot/L"fixture.wimg").c_str());setRestoreStep(host,1);}imageLayout(host);
   if(operationId==121)for(auto c:{skipBox,verifyBox})labelFits(c);if(operationId==124)for(auto c:{eraseBox,zeroBox,partsBox,growBox})labelFits(c);
   SendMessageW(host,WM_VSCROLL,SB_BOTTOM,0);RECT client{};GetClientRect(host,&client);auto action=rectIn(host,GetDlgItem(host,105));requireUi((action.top>=0&&action.bottom<=client.bottom),"primary action reachable at scroll bottom");auto status=rectIn(host,statusBox);requireUi(status.bottom<=action.top,"status content must not overlap footer action");
   SCROLLINFO scroll{sizeof(scroll),SIF_ALL};GetScrollInfo(host,SB_VERT,&scroll);requireUi(scroll.nMax<ui::d(2000),"scroll extent stays finite across modes");SendMessageW(host,WM_VSCROLL,SB_TOP,0);SendMessageW(GetDlgItem(host,105),WM_SETFOCUS,0,0);MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}action=rectIn(host,GetDlgItem(host,105));requireUi(action.top>=0&&action.bottom<=client.bottom,"keyboard focus reveals footer action");
  }
  resultShown=true;shown.state=1;imageLayout(host);SendMessageW(host,WM_VSCROLL,SB_BOTTOM,0);auto done=rectIn(host,GetDlgItem(host,142));RECT client{};GetClientRect(host,&client);requireUi(done.bottom<=client.bottom,"result actions reachable");resultShown=false;
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);resultShown=true;shown.state=1;lastOutput=(fixtureRoot/L"fixture.wimg").c_str();lastSha=L"abc";jobHasDisk=true;jobDisk.bus=L"USB";jobDisk.osKnown=true;jobDisk.state.running=false;imageLayout(host);SendMessageW(host,WM_VSCROLL,SB_BOTTOM,0);std::vector<RECT> actions;for(int id:{109,148,147,143,149}){auto r=rectIn(host,GetDlgItem(host,id));requireUi(r.top>=0&&r.bottom<=client.bottom,"all capture-result actions reachable");for(auto&other:actions){RECT intersection{};requireUi(!IntersectRect(&intersection,&r,&other),"capture-result footer actions must not overlap");}actions.push_back(r);}resultShown=false;
  // B1: house header, workflow action row, list metrics that follow the window's DPI
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(PartitionsButton,BN_CLICKED),0);requireUi(partitionsShown==partitionsReady&&(partitionsReady||!partitions.window()),"while Partitions is held back, its command must not open the page");
  for(int operationId:{121,122,123,124}){SendMessageW(host,WM_COMMAND,MAKEWPARAM(operationId,BN_CLICKED),0);requireUi(text(heading)==L"Fixmere Disk","the header names the tool, not the operation");requireUi(!text(subtitle).empty()&&GetDlgItem(host,5)==nullptr,"one sub-header sentence and no second title in the rail");}
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);resultShown=false;imageLayout(host);SendMessageW(host,WM_VSCROLL,SB_TOP,0);
  {auto first=rectIn(host,GetDlgItem(host,105));RECT c0{};GetClientRect(host,&c0);requireUi(first.left>=ui::d(192)&&first.right<=c0.right&&first.top>ui::d(0)&&(GetWindowLongPtrW(GetDlgItem(host,105),GWL_STYLE)&WS_VISIBLE)&&GetPropW(GetDlgItem(host,105),L"FixmerePrimary"),"Capture image sits in the pinned footer, visible and primary");}
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(124,BN_CLICKED),0);SetWindowTextW(sourceBox,(fixtureRoot/L"fixture.wimg").c_str());setRestoreStep(host,1);imageLayout(host);SendMessageW(host,WM_VSCROLL,SB_TOP,0);
  {auto back=rectIn(host,GetDlgItem(host,108)),go=rectIn(host,GetDlgItem(host,105));requireUi(back.top==go.top&&back.left==ui::d(192)&&back.right<=go.left,"Back comes before the main action in one row");}
  auto ordered=[&](std::initializer_list<int> ids,const char*why){long long last=-1;for(int id:ids){auto r=rectIn(host,GetDlgItem(host,id));const long long key=(long long)r.top*100000+r.left;requireUi(key>last,why);last=key;}};
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);resultShown=true;shown.state=1;lastOutput=(fixtureRoot/L"fixture.wimg").c_str();lastSha=L"abc";jobHasDisk=true;jobDisk.bus=L"USB";jobDisk.osKnown=true;jobDisk.state.running=false;imageLayout(host);SendMessageW(host,WM_VSCROLL,SB_TOP,0);
  ordered({109,148,143,149,147},"capture result actions follow the workflow, the next capture last");requireUi(GetPropW(GetDlgItem(host,147),L"FixmerePrimary")&&!GetPropW(GetDlgItem(host,143),L"FixmerePrimary"),"only the main result action is primary");
  jobDisk.bus=L"NVMe";jobDisk.state.running=true;imageLayout(host);
  requireUi((GetWindowLongW(GetDlgItem(host,142),GWL_STYLE)&WS_VISIBLE)&&!(GetWindowLongW(GetDlgItem(host,147),GWL_STYLE)&WS_VISIBLE),"fixed system disk capture shows Done, with no next-card action");
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(122,BN_CLICKED),0);resultShown=true;shown.state=1;imageLayout(host);SendMessageW(host,WM_VSCROLL,SB_TOP,0);ordered({109,148,142},"verify result actions: report, SHA, then Done");requireUi(GetPropW(GetDlgItem(host,142),L"FixmerePrimary")!=nullptr,"Done is the main verify-result action");resultShown=false;
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(122,BN_CLICKED),0);imageLayout(host);
  {RECT cr{};GetClientRect(imagesList,&cr);int sum=0;for(int c=0;c<5;++c)sum+=ListView_GetColumnWidth(imagesList,c);requireUi(sum<=cr.right&&sum>=cr.right-1,"image columns fill the list's client width (its own scroll bar excluded) without a sideways scroll bar");}
 }
 // D2: the action row is pinned inside the client at the default and the minimum size (96 and 120 DPI), with no scrolling; the compression box is as tall as the fields
 for(UINT scale:{96u,120u}){RECT bounds{0,0,1350,900};SendMessageW(host,WM_DPICHANGED,MAKELONG(scale,scale),LPARAM(&bounds));
  for(auto size:{std::pair<int,int>{1080,900},std::pair<int,int>{900,440}}){SetWindowPos(host,nullptr,0,0,ui::d(size.first),ui::d(size.second),SWP_NOZORDER|SWP_NOMOVE);
   for(int operationId:{121,123,124,122}){resultShown=false;SendMessageW(host,WM_COMMAND,MAKEWPARAM(operationId,BN_CLICKED),0);if(operationId==124){SetWindowTextW(sourceBox,(fixtureRoot/L"fixture.wimg").c_str());imageLayout(host);auto restore=rectIn(host,GetDlgItem(host,136)),more=rectIn(host,GetDlgItem(host,167)),list=rectIn(host,imagesList);requireUi(restore.top==more.top&&restore.left>=more.right&&restore.right<=list.right&&restore.bottom<=list.top&&!(GetWindowLongPtrW(actionFooter,GWL_STYLE)&WS_VISIBLE),"toolbar Restore fits above the list with no footer at both window sizes");setRestoreStep(host,1);}imageLayout(host);SendMessageW(host,WM_VSCROLL,SB_TOP,0);
    RECT client{};GetClientRect(host,&client);auto action=rectIn(host,GetDlgItem(host,105));requireUi(action.top>=0&&action.bottom<=client.bottom&&(GetWindowLongPtrW(GetDlgItem(host,105),GWL_STYLE)&WS_VISIBLE),"the main action is inside the client at the top of the page");
    if(operationId==122){RECT list{};GetClientRect(imagesList,&list);requireUi(list.bottom>=ui::d(116),"the image list keeps room for four rows");}requireUi(GetWindowLongPtrW(actionFooter,GWL_STYLE)&WS_CLIPSIBLINGS,"the footer clips its siblings so it cannot paint over the action buttons");
    if(operationId==121){auto first=rectIn(host,levelButtons[0]),last=rectIn(host,levelButtons[3]),note=rectIn(host,levelNote);requireUi(first.bottom-first.top>=ui::d(28)&&first.bottom-first.top==last.bottom-last.top&&first.top<=last.top&&(GetWindowLongPtrW(levelButtons[3],GWL_STYLE)&WS_VISIBLE)&&!GetDlgItem(host,115)&&last.right<=note.right+ui::d(1)&&note.top>=last.bottom,"the four compression steps fit their row, with the estimate under them");}
    if(operationId==121){
     auto path=rectIn(host,destinationBox),pattern=rectIn(host,patternBox),name=rectIn(host,nameBox),browse=rectIn(host,GetDlgItem(host,101));
     /* edit boxes sit inset inside their field frames, so edges are compared within the frame inset */
     const LONG inset=ui::d(12);
     requireUi(pattern.top>=name.bottom&&std::abs(pattern.right-browse.right)<=inset&&path.right-path.left>=ui::d(size.first-480)&&browse.top<=path.top&&browse.bottom>=path.bottom&&browse.left>path.right,"Capture gives path and Pattern full rows with room for Browse");
     requireUi(action.right>=client.right-ui::d(26),"Capture is aligned to the right edge of the content");
    }
    SendMessageW(host,WM_VSCROLL,SB_BOTTOM,0);auto pinned=rectIn(host,GetDlgItem(host,105));requireUi((pinned.top==action.top&&pinned.bottom==action.bottom),"scrolling leaves the main action pinned");
    RECT footer{};GetWindowRect(actionFooter,&footer);requireUi(SendMessageW(actionFooter,WM_NCHITTEST,0,MAKELPARAM(footer.left+2,footer.top+2))==HTCLIENT,"the footer blocks clicks to covered content");bool aboveFooter=false;for(HWND c=GetWindow(host,GW_CHILD);c&&c!=actionFooter;c=GetWindow(c,GW_HWNDNEXT))if(c==GetDlgItem(host,105))aboveFooter=true;requireUi(aboveFooter,"the main action stays above the click-blocking footer");}}}
 {operation=3;modeChanged(host);
  for(int width:{900,1375}){
   SetWindowPos(host,nullptr,0,0,ui::d(width),ui::d(950),SWP_NOZORDER|SWP_NOMOVE);
   const auto source=rectIn(host,diskCombo),target=rectIn(host,targetCombo);
   requireUi(source.top<target.top&&source.left==target.left,"classic Clone stacks its disk selectors");
   requireUi(!GetDlgItem(host,187)&&!GetDlgItem(host,188),"layout selector is absent");
   for(HWND option:{liveBox,eraseBox,zeroBox})
    requireUi((GetWindowLongPtrW(option,GWL_STYLE)&WS_VISIBLE)!=0,"Classic Clone shows the three options");
  }
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);
  requireUi(rectIn(host,nameBox).top<rectIn(host,destinationBox).top,"classic Capture puts naming before the destination");
  SendMessageW(host,WM_VSCROLL,SB_BOTTOM,0);
  const auto action=rectIn(host,GetDlgItem(host,105));
  for(HWND option:{skipBox,verifyBox})
   requireUi(rectIn(host,option).bottom<=action.top,"scrolling brings every option above the footer");
 }
 // B1: dialogs use the house seam and default to the safe answer; stock message boxes are gone
 {report=L"Report body";askAnswer=IDOK;askCalls=0;{std::ofstream f(fixtureRoot/L"old-report.txt");f<<"old";}
  requireUi(!saveReportTo(host,(fixtureRoot/L"old-report.txt").wstring())&&askCalls==1&&askTitle==L"Fixmere Disk"&&mbCalls==0,"an existing report file is refused with a house dialog");
  requireUi(saveReportTo(host,(fixtureRoot/L"new-report.txt").wstring())&&askCalls==1&&fs::exists(fixtureRoot/L"new-report.txt"),"a new report is written without a question");
  requireUi(!saveReportTo(host,L"CON")&&askCalls==2,"a refused report path is explained, not ignored");
  status(toneWarn,live::releaseHint,L"");requireUi(fixRelease,"fixture shows the release offer");askCalls=0;askAnswer=IDCANCEL;releaseNext=false;SendMessageW(host,WM_COMMAND,MAKEWPARAM(146,BN_CLICKED),0);
  requireUi(askCalls==1&&!releaseNext&&askDefault==IDCANCEL&&mbCalls==0,"the release question is a house dialog that defaults to Cancel");askAnswer=IDYES;SendMessageW(host,WM_COMMAND,MAKEWPARAM(146,BN_CLICKED),0);requireUi(releaseNext,"a confirmed release is remembered for the retry");releaseNext=false;
  askAnswer=100;askCalls=0;requireUi(confirmStart(host,L"details",true)&&askCalls==2&&askDefault==IDCANCEL&&askTitle==L"Fixmere Disk"&&askInstruction==L"Last check: erase this disk?","the overwrite needs two confirmations through the house seam, both defaulting to Cancel");askCalls=0;askAnswer=100;requireUi(confirmStart(host,L"details",false)&&askCalls==1,"capture asks once");askAnswer=IDCANCEL;requireUi(!confirmStart(host,L"details",true),"Cancel declines the overwrite");
  operation=3;askAnswer=200;requireUi(confirmStop(host)&&askDefault==IDCANCEL&&askTitle==L"Fixmere Disk","stopping a clone uses the house seam and defaults to Keep running");askAnswer=IDCANCEL;requireUi(!confirmStop(host),"Keep running is the safe answer");operation=1;}
 {// Verify and Enter act on the rows the technician sees: the search filter counts, and Enter on a folder row opens or closes it
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(122,BN_CLICKED),0);
  const auto kept=imageEntries;const auto folder=(fixtureRoot/L"Rows").wstring();
  const auto fill=[&]{imageEntries.clear();for(auto name:{L"alpha.wimg",L"beta.wimg",L"gamma.wimg"}){ImageEntry e{};e.folder=folder;e.name=name;e.path=folder+L"\\"+name;imageEntries.push_back(e);}fillImagesList();};
  const auto pickRow=[&](int row){ListView_SetItemState(imagesList,-1,0,LVIS_SELECTED|LVIS_FOCUSED);ListView_SetItemState(imagesList,row,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);};
  imageFilter.clear();fill();pickRow(0);requireUi(folderSelection().size()==3,"a folder row stands for all its images");
  imageFilter=L"beta";fill();pickRow(0);requireUi(folderSelection().size()==1&&folderSelection()[0]==folder+L"\\beta.wimg","Verify leaves out images the search hides");
  imageFilter.clear();SendMessageW(host,WM_COMMAND,MAKEWPARAM(124,BN_CLICKED),0);setRestoreStep(host,0);fill();
  SetWindowTextW(sourceBox,(folder+L"\\alpha.wimg").c_str());pickRow(0);SetFocus(imagesList);requireUi(GetFocus()==imagesList,"the image list takes the focus");
  SendMessageW(host,WM_COMMAND,IDOK,0);requireUi(restoreStep==0&&collapsed(folder),"Enter on a folder row closes the folder and stays on Image");
  pickRow(0);SendMessageW(host,WM_COMMAND,IDOK,0);requireUi(restoreStep==0&&!collapsed(folder),"Enter opens the folder again");
  pickRow(1);SetFocus(imagesList);SendMessageW(host,WM_COMMAND,IDOK,0);requireUi(restoreStep==1,"Enter on an image goes to Destination");
  setRestoreStep(host,0);imageEntries=kept;SetWindowTextW(sourceBox,L"");fillImagesList();SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);
 }
 {
  CaptureStart capture;capture.sourceId=L"simulated-live-disk";capture.live=true;
  capture.destination=(fixtureRoot/L"boot-checkpoint.wimg").wstring();
  Hooks journal; journal.sourceId=capture.sourceId;
  const auto file=journalPath(capture.destination);
  {std::ofstream interrupted(fs::path(file),std::ios::binary);
   interrupted<<journalHeader(journal,Chunk*4,{{Chunk/2,Chunk*2}})<<"chunk 8192 0 0 0\n";}
  CaptureDiscard discard;
  askAnswer=IDYES;askCalls=0;
  requireUi(!offerResume(host,capture,discard)&&askCalls==1&&!capture.resuming,"a torn first EFI checkpoint cannot be resumed");
  askAnswer=IDNO;
  requireUi(offerResume(host,capture,discard)&&discard.image==capture.destination&&discard.journal.chunks.empty()&&fs::exists(file),
            "a matching empty checkpoint offers a reviewed restart without deleting anything yet");
  fs::remove(file);
 }
 {
  const auto previousImage=jobImage;
  const auto savedMode=operation;
  const auto folder=fixtureRoot/L"automatic-reports";
  fs::create_directory(folder);
  auto reportFor=[&](int modeValue,const wchar_t* name,const std::wstring& detail){
   operation=modeValue;jobImage=(folder/name).wstring();
   Handle pin;pinReportFolder(pin,jobImage);
   Result result;result.success=true;result.sha256=std::wstring(64,L'a');result.message=detail;
   requireUi(!saveNextToImage(pin,L"Completed",result,L"").reportError,"save beside the fixture image");
   for(const auto& file:fs::directory_iterator(folder)){
    if(file.path().filename().wstring().rfind(std::wstring(name)+L".report-",0)!=0)continue;
    std::ifstream input(file.path(),std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input),{});
   }
   return std::string{};
  };
  const auto sha=L"SHA-256: "+std::wstring(64,L'a');
  const auto capture=reportFor(1,L"capture.wimg",L"Live source on C:" L"\\Users\\Fixture\\image.wimg.\r\n"+sha);
  const auto verify=reportFor(2,L"verify.wimg",L"Image comment: fixture-serial");
  requireUi(capture.find("Live source")!=std::string::npos&&capture.find("Fixture\\image")==std::string::npos&&
            capture.find("SHA-256: ")==capture.rfind("SHA-256: "),"capture report redacts live notes and writes one checksum");
  requireUi(verify.find("SHA-256: ")!=std::string::npos&&verify.find("fixture-serial")==std::string::npos,
            "automatic Verify report omits image metadata");
  operation=savedMode;jobImage=previousImage;
 }
 {// Compression is one choice: one tab stop, arrow keys move it, screen readers hear radio buttons. The partition map takes the keyboard and names each partition.
  const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);
  physical::Disk disk;disk.model=L"Fixture";disk.state.number=1;disk.state.bytes=64ull<<30;disk.rawReadable=true;disk.osKnown=true;
  physical::Part efi,data;efi.start=1<<20;efi.length=100ull<<20;efi.kind=L"EFI";efi.number=1;data.start=101ull<<20;data.length=60ull<<30;data.used=20ull<<30;data.kind=L"Data";data.fs=L"NTFS";data.label=L"Windows";data.number=2;disk.parts={efi,data};
  hardwareDisks={disk};for(auto c:{diskCombo,targetCombo}){SendMessageW(c,CB_RESETCONTENT,0,0);SendMessageW(c,CB_ADDSTRING,0,LPARAM(L"Fixture"));SendMessageW(c,CB_SETCURSEL,0,0);}
  selectedCompression=1;showLevel();imageLayout(host);
  const auto stops=[&]{std::string s;for(HWND c:levelButtons)s+=GetWindowLongPtrW(c,GWL_STYLE)&WS_TABSTOP?'1':'0';return s;};
  requireUi(stops()=="0100"&&(SendMessageW(levelButtons[1],WM_GETDLGCODE,0,0)&DLGC_WANTARROWS),"compression has one tab stop and takes the arrow keys");
  SendMessageW(levelButtons[1],WM_KEYDOWN,VK_RIGHT,0);requireUi(selectedCompression==2&&stops()=="0010","Right chooses the next level");
  SendMessageW(levelButtons[2],WM_KEYDOWN,VK_UP,0);SendMessageW(levelButtons[1],WM_KEYDOWN,VK_LEFT,0);SendMessageW(levelButtons[0],WM_KEYDOWN,VK_LEFT,0);requireUi(selectedCompression==3&&stops()=="0001","Up and Left go back and around the end");
  EnableWindow(levelButtons[0],FALSE);SendMessageW(levelButtons[3],WM_KEYDOWN,VK_DOWN,0);requireUi(selectedCompression==1,"a disabled choice is skipped");EnableWindow(levelButtons[0],TRUE);
  const auto read=[](HWND c,long& role,long& state){IAccessible* a=nullptr;VARIANT self{},v{};self.vt=VT_I4;role=state=0;if(FAILED(AccessibleObjectFromWindow(c,DWORD(OBJID_CLIENT),IID_IAccessible,reinterpret_cast<void**>(&a))))return;if(SUCCEEDED(a->get_accRole(self,&v))&&v.vt==VT_I4)role=v.lVal;if(SUCCEEDED(a->get_accState(self,&v))&&v.vt==VT_I4)state=v.lVal;a->Release();};
  long role=0,state=0;read(levelButtons[1],role,state);requireUi(role==ROLE_SYSTEM_RADIOBUTTON&&(state&STATE_SYSTEM_CHECKED),"a screen reader hears a checked radio button");
  read(levelButtons[2],role,state);requireUi(role==ROLE_SYSTEM_RADIOBUTTON&&!(state&STATE_SYSTEM_CHECKED),"the other levels are not checked");
  const auto name=[](HWND c){IAccessible* a=nullptr;VARIANT self{};self.vt=VT_I4;BSTR s=nullptr;std::wstring out;if(SUCCEEDED(AccessibleObjectFromWindow(c,DWORD(OBJID_CLIENT),IID_IAccessible,reinterpret_cast<void**>(&a)))){if(a->get_accName(self,&s)==S_OK&&s)out=s;SysFreeString(s);a->Release();}return out;};
  requireUi(name(diskCombo)==L"Disk to capture"&&name(targetCombo)==L"Destination disk"&&name(commentBox)==L"Comment (optional)","lists and fields say their own names, not the partition map's");
  status(toneWarn,L"Fixture headline",L"Fixture detail");requireUi(name(statusBox)==L"Fixture headline","the message says its headline");
  requireUi((GetWindowLongPtrW(layoutTop,GWL_STYLE)&WS_TABSTOP)&&(SendMessageW(layoutTop,WM_GETDLGCODE,0,0)&DLGC_WANTARROWS),"the partition map takes the keyboard");
  const auto says=[](HWND c,const wchar_t* part){return text(c).find(part)!=std::wstring::npos;};
  SendMessageW(layoutTop,WM_SETFOCUS,0,0);requireUi(says(layoutTop,L"Source, 1 of 3")&&says(layoutTop,L"EFI")&&says(layoutTop,L"104.9 MB"),"focus reads the first partition");
  SendMessageW(layoutTop,WM_KEYDOWN,VK_RIGHT,0);requireUi(says(layoutTop,L"2 of 3")&&says(layoutTop,L"Windows")&&says(layoutTop,L"NTFS")&&says(layoutTop,L"used"),"Right reads the next partition with its size and use");
  SendMessageW(layoutTop,WM_KEYDOWN,VK_END,0);SendMessageW(layoutTop,WM_KEYDOWN,VK_RIGHT,0);requireUi(says(layoutTop,L"3 of 3")&&says(layoutTop,L"Unallocated"),"the last block stays selected at the end");
  SendMessageW(layoutTop,WM_KILLFOCUS,0,0);requireUi(!GetPropW(layoutTop,L"FixmereMapAt")&&!IsWindowVisible(mapTip),"leaving the map hides its details");
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(123,BN_CLICKED),0);for(auto c:{diskCombo,targetCombo}){SendMessageW(c,CB_RESETCONTENT,0,0);SendMessageW(c,CB_ADDSTRING,0,LPARAM(L"Fixture"));SendMessageW(c,CB_SETCURSEL,0,0);}hardwareDisks={disk};imageLayout(host);
  SendMessageW(mapBox,WM_SETFOCUS,0,0);requireUi(says(mapBox,L"Destination now, 1 of 6"),"the destination map says what is on the disk now");
  SendMessageW(mapBox,WM_KEYDOWN,VK_END,0);requireUi(says(mapBox,L"After clone, 6 of 6"),"a planned layout is never read as the present one");SendMessageW(mapBox,WM_KILLFOCUS,0,0);
  hardwareDisks.clear();for(auto c:{diskCombo,targetCombo})SendMessageW(c,CB_RESETCONTENT,0,0);SendMessageW(mapBox,WM_SETFOCUS,0,0);requireUi(says(mapBox,L"No disk layout"),"an empty map says so");SendMessageW(mapBox,WM_KILLFOCUS,0,0);
  SendMessageW(host,WM_COMMAND,MAKEWPARAM(121,BN_CLICKED),0);if(SUCCEEDED(com))CoUninitialize();
 }
 // B1: painting creates no font, and High Contrast paints no fixed tint
 {HDC screen=GetDC(nullptr);HDC mem=CreateCompatibleDC(screen);HBITMAP bmp=CreateCompatibleBitmap(screen,600,200);auto oldBitmap=SelectObject(mem,bmp);MapRow row;row.known=true;row.name=L"Source";row.disk=L"Disk 0";row.title=L"Fixture disk";row.bytes=512ull<<30;row.detail=L"512 GB\nGPT  SATA";physical::Part part;part.start=1<<20;part.length=100ull<<20;part.kind=L"EFI";part.number=1;row.parts.push_back(part);RECT area{0,0,600,200};
  drawDisk(host,mem,area,row,false,L"empty");const int before=fontsMade;drawDisk(host,mem,area,row,false,L"empty");drawDisk(host,mem,area,row,true,L"empty");requireUi(fontsMade==before,"painting a disk creates no font");SelectObject(mem,oldBitmap);DeleteObject(bmp);DeleteDC(mem);ReleaseDC(nullptr,screen);}
 {const std::vector<COLORREF> literals{RGB(214,140,40),RGB(221,227,233),RGB(190,200,210),RGB(150,165,180),RGB(234,243,251),RGB(231,246,237),RGB(252,235,235),RGB(140,150,160),RGB(40,140,120),RGB(120,90,170),RGB(247,249,251),RGB(247,248,250),RGB(224,230,236),RGB(160,172,186),RGB(222,230,238),RGB(240,245,251),RGB(226,242,230),RGB(236,240,246),RGB(200,214,229),RGB(220,226,232),RGB(220,241,228),RGB(250,226,226),RGB(212,230,248),RGB(200,212,226),RGB(232,241,250),RGB(234,239,244),RGB(190,200,210),RGB(205,213,222),RGB(130,142,156)};
  const auto paintsLiteral=[&](const std::function<void(HDC,RECT)>&draw){const int W=700,H=260;BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),W,-H,1,32,BI_RGB,0,0,0,0,0};void*bits=nullptr;HDC dc=CreateCompatibleDC(nullptr);HBITMAP bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);auto old=SelectObject(dc,bmp);RECT r{0,0,W,H};HBRUSH white=CreateSolidBrush(RGB(255,255,255));FillRect(dc,&r,white);DeleteObject(white);draw(dc,r);GdiFlush();
   bool hit=false;const auto*pixels=static_cast<const DWORD*>(bits);for(int i=0;i<W*H&&!hit;++i){const COLORREF c=RGB((pixels[i]>>16)&255,(pixels[i]>>8)&255,pixels[i]&255);hit=std::find(literals.begin(),literals.end(),c)!=literals.end();}SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);return hit;};
  ui::highContrast=true;ui::ink=ui::muted=GetSysColor(COLOR_WINDOWTEXT);ui::accent=GetSysColor(COLOR_HIGHLIGHT);ui::ground=ui::white=GetSysColor(COLOR_WINDOW);
  MapRow row;row.known=true;row.name=L"Source";row.disk=L"Disk 0";row.title=L"Fixture disk";row.bytes=512ull<<30;row.detail=L"512 GB\nGPT  SATA";row.tail=1;row.tailStart=300ull<<30;row.removable=true;uint64_t at=1<<20,number=1;for(const wchar_t*kind:{L"EFI",L"MSR",L"Recovery",L"Other",L"NTFS"}){physical::Part part;part.start=at;part.length=40ull<<30;part.used=10ull<<30;part.kind=kind;part.fs=L"NTFS";part.label=L"Label";part.number=uint32_t(number++);row.parts.push_back(part);at+=(50ull<<30);}
  physical::Disk disk;disk.model=L"Fixture";disk.bus=L"USB";disk.state.number=1;disk.state.bytes=512ull<<30;disk.state.layout="GPT";disk.parts=row.parts;hardwareDisks={disk};restoreStep=1;bool leaked=false;
  for(int state:{0,1,2}){shown=Shown{};shown.state=state;shown.total=100;shown.done=50;leaked=leaked||paintsLiteral([&](HDC dc,RECT r){RECT top=r;top.bottom=140;drawDisk(host,dc,top,row,false,L"empty",0.5);RECT low=r;low.top=150;drawDisk(host,dc,low,MapRow{},false,L"No disk selected");});}
  leaked=leaked||paintsLiteral([&](HDC dc,RECT r){DRAWITEMSTRUCT item{};item.CtlType=ODT_COMBOBOX;item.CtlID=104;item.itemID=0;item.itemAction=ODA_DRAWENTIRE;item.itemState=ODS_SELECTED;item.hwndItem=diskCombo;item.hDC=dc;item.rcItem=r;item.rcItem.bottom=60;drawDiskItem(&item);});
  leaked=leaked||paintsLiteral([&](HDC dc,RECT r){DRAWITEMSTRUCT item{};item.CtlType=ODT_STATIC;item.CtlID=145;item.itemAction=ODA_DRAWENTIRE;item.hwndItem=stepper;item.hDC=dc;item.rcItem=r;item.rcItem.bottom=40;drawStepper(&item);});
  requireUi(kindColor(L"EFI")==ui::accent&&kindColor(L"Linux")==ui::accent,"partition kinds use the system accent in High Contrast");
  ui::highContrast=false;ui::ink=RGB(24,45,63);ui::muted=RGB(71,89,105);ui::accent=RGB(20,83,135);ui::ground=RGB(242,246,249);ui::white=RGB(255,255,255);hardwareDisks.clear();restoreStep=0;shown=Shown{};requireUi(!leaked,"High Contrast paints no fixed tint in the disk drawings, disk list and step bar");}
 DestroyWindow(host);RegDeleteTreeW(HKEY_CURRENT_USER,imageFoldersKey);std::cout<<"PASS imaging small-screen actions, scroll, labels and focus at 100/150%\n";return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}

