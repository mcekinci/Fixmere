// Fixmere Privacy core against a stand-in registry: state, apply, the undo record, and undo putting back exactly what was there.
#define FIXMERE_PRIVACY_TEST
#include "../src/fixmere_privacy.cpp"

static std::wstring closePrompt;
static HRESULT WINAPI confirm(const TASKDIALOGCONFIG* dialog,int* button,int*,BOOL*){
 *button=dialog->pButtons[0].nButtonID;
 if(*button==IDOK){closePrompt=dialog->pszContent;*button=IDCANCEL;}
 return S_OK;
}
static std::wstring label(HWND window){wchar_t text[64]{};GetWindowTextW(window,text,64);return text;}
#include <cstdio>
#include <iterator>
#include <map>
#pragma comment(lib,"oleacc.lib")
static int heard=0;static HWND listened=nullptr;static void CALLBACK onLive(HWINEVENTHOOK,DWORD,HWND h,LONG,LONG,DWORD,DWORD){if(h==listened)++heard;}
static std::wstring spoken(HWND h){IAccessible* a=nullptr;VARIANT self{};self.vt=VT_I4;BSTR s=nullptr;if(FAILED(AccessibleObjectFromWindow(h,DWORD(OBJID_CLIENT),IID_IAccessible,reinterpret_cast<void**>(&a))))return {};a->get_accName(self,&s);a->Release();std::wstring out=s?s:L"";SysFreeString(s);return out;}
static void pumpFor(int& flag){MSG m{};for(int i=0;i<60;++i){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}if(flag)return;Sleep(5);}}
int main(){int failures=0;auto check=[&](bool ok,const char* what){if(!ok){std::printf("FAIL %s\n",what);++failures;}};
 std::map<std::wstring,DWORD> reg;bool refuse=false;std::wstring refusedName,unreadableName;
 fixmere_privacy::read=[&](const std::wstring& k,const std::wstring& n,DWORD& v){auto it=reg.find(k+L"|"+n);if(n==unreadableName||it==reg.end())return false;v=it->second;return true;};
 fixmere_privacy::write=[&](const std::wstring& k,const std::wstring& n,const DWORD* v){if(refuse||n==refusedName)return false;if(v)reg[k+L"|"+n]=*v;else reg.erase(k+L"|"+n);return true;};
 std::map<std::wstring,std::wstring> texts; // values of another type (REG_SZ) that read() cannot see
 fixmere_privacy::lookup=[&](const std::wstring& k,const std::wstring& n)->LSTATUS{
  if(n==unreadableName)return ERROR_ACCESS_DENIED;
  return reg.count(k+L"|"+n)||texts.count(k+L"|"+n)?ERROR_SUCCESS:ERROR_FILE_NOT_FOUND;};
 wchar_t tmp[MAX_PATH]{};GetTempPathW(MAX_PATH,tmp);const std::wstring root=std::wstring(tmp)+L"fixmere_privacy-test-"+std::to_wstring(GetCurrentProcessId());
 SetEnvironmentVariableW(L"LOCALAPPDATA",root.c_str());
 const auto& all=fixmere_privacy::switches();check(all.size()==10,"the ten per-user OFGB switches");
 for(auto& s:all)for(auto& v:s.values)check(v.off==0&&v.on==1,"each value is 0 for off and 1 for on, as OFGB writes it");
 check(!fixmere_privacy::isOff(all[0]),"a missing value is Windows' default: ads on");
 const size_t settings=6; // three values
 reg[std::wstring(all[settings].values[0].key)+L"|"+all[settings].values[0].name]=0;check(!fixmere_privacy::isOff(all[settings]),"a switch is off only when all its values are off");
 reg[std::wstring(all[8].values[0].key)+L"|"+all[8].values[0].name]=7; // an odd value that was there before
 std::wstring why;check(fixmere_privacy::apply({{0,true},{settings,true},{8,true}},why)&&fixmere_privacy::isOff(all[0])&&fixmere_privacy::isOff(all[settings])&&fixmere_privacy::isOff(all[8]),"apply turns the chosen switches off");
 check(fixmere_privacy::canUndo(),"apply leaves an undo record");
 check(fixmere_privacy::undo(why)&&!fixmere_privacy::canUndo(),"undo uses the record and removes it");
 check(reg.count(std::wstring(all[0].values[0].key)+L"|"+all[0].values[0].name)==0,"undo deletes a value that was not there");
 check(reg[std::wstring(all[8].values[0].key)+L"|"+all[8].values[0].name]==7&&reg[std::wstring(all[settings].values[0].key)+L"|"+all[settings].values[0].name]==0,"undo puts back the exact old values");
 check(fixmere_privacy::apply({{0,true}},why)&&fixmere_privacy::apply({{0,false}},why),"a switch can be turned back on");
 DWORD v=9;check(fixmere_privacy::read(all[0].values[0].key,all[0].values[0].name,v)&&v==1,"turning on writes 1");
 refuse=true;check(!fixmere_privacy::apply({{0,false},{1,true}},why)&&!why.empty(),"a refused write is reported");refuse=false;
 check(fixmere_privacy::canUndo()&&fixmere_privacy::undo(why)&&fixmere_privacy::isOff(all[0]),
       "a fully refused Apply preserves the earlier Undo record");
 refuse=true;check(!fixmere_privacy::apply({{1,true}},why)&&!fixmere_privacy::canUndo(),"a refused first Apply leaves Undo unavailable");refuse=false;
 const auto& first=all[0].values[0];const auto firstKey=std::wstring(first.key)+L"|"+first.name;
 const auto& second=all[1].values[0];const auto secondKey=std::wstring(second.key)+L"|"+second.name;
 reg.erase(firstKey);
 check(fixmere_privacy::apply({{0,true}},why),"create a value before simulating a failed lookup");
 unreadableName=first.name;
 check(!fixmere_privacy::undo(why)&&fixmere_privacy::canUndo()&&reg.count(firstKey)&&why.find(first.name)!=std::wstring::npos,
       "Undo reports an unreadable value and keeps the record");
 unreadableName.clear();
 check(fixmere_privacy::undo(why)&&!reg.count(firstKey),"Undo can retry after reads are restored");
 const auto mockWrite=fixmere_privacy::write;
 bool stagedBeforeWrite=false;
 fixmere_privacy::write=[&](const std::wstring& k,const std::wstring& n,const DWORD* value){
  std::wifstream staged(fixmere_privacy::journal()+L".pending",std::ios::binary);std::wstring header,entry;
  stagedBeforeWrite=std::getline(staged,header)&&std::getline(staged,entry)&&entry.rfind(L"2 ",0)==0;
  return mockWrite(k,n,value);};
 check(fixmere_privacy::apply({{0,true}},why)&&stagedBeforeWrite,"Apply records an in-progress entry before writing Windows");
 fixmere_privacy::write=mockWrite;
 check(fixmere_privacy::undo(why)&&!reg.count(firstKey),"the recorded write can be undone");
 const auto stage=fixmere_privacy::journal()+L".pending";
 HANDLE blocked=INVALID_HANDLE_VALUE;bool locked=false;
 fixmere_privacy::write=[&](const std::wstring& k,const std::wstring& n,const DWORD* value){
  if(value){
   blocked=CreateFileW(stage.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                       nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
   if(blocked!=INVALID_HANDLE_VALUE){
    OVERLAPPED range{};range.Offset=DWORD(std::wstring(L"Fixmere Privacy 3\n").size());
    locked=LockFileEx(blocked,LOCKFILE_EXCLUSIVE_LOCK|LOCKFILE_FAIL_IMMEDIATELY,0,1,0,&range)!=FALSE;}
  }
  return mockWrite(k,n,value);};
 const bool appliedWithLockedRecord=fixmere_privacy::apply({{0,true}},why);
 if(blocked!=INVALID_HANDLE_VALUE)CloseHandle(blocked);
 fixmere_privacy::write=mockWrite;
 check(locked&&!appliedWithLockedRecord&&!reg.count(firstKey)&&why.find(L"rolled back")!=std::wstring::npos,
       "a journal update failure rolls back the registry write immediately");
 {std::wofstream out(fixmere_privacy::journal()+L".pending",std::ios::binary);
  out<<L"Fixmere Privacy 3\n2 0 0 0 "<<first.key<<L'\t'<<first.name<<L'\n';}
 reg[firstKey]=7;
 check(fixmere_privacy::canUndo()&&!fixmere_privacy::undo(why)&&why.find(L"Interrupted Apply")!=std::wstring::npos&&reg[firstKey]==7,
       "Undo keeps and reports an interrupted write when the value does not match either recorded state");
 reg[firstKey]=0;
 check(fixmere_privacy::undo(why)&&!reg.count(firstKey)&&!fixmere_privacy::canUndo(),"Undo recovers an interrupted write that matches Apply");
 check(fixmere_privacy::apply({{0,true},{1,true}},why),"write two values before testing Undo conflicts");
 reg[firstKey]=7;
 check(!fixmere_privacy::undo(why)&&why.find(std::wstring(L"Changed since Apply: ")+all[0].label+L".")!=std::wstring::npos&&reg[firstKey]==7&&!reg.count(secondKey),
       "Undo preserves a newer value, reports it by the switch's name, and restores the other entry");
 reg[firstKey]=0;reg[secondKey]=0;
 check(fixmere_privacy::undo(why)&&!reg.count(firstKey)&&reg.count(secondKey),"Undo retry only visits values it has not already restored");
 reg.erase(secondKey);
 {const auto key=std::wstring(all[9].values[0].key)+L"|"+all[9].values[0].name;texts[key]=L"set by policy";
  check(!fixmere_privacy::apply({{9,true}},why)&&why.find(L"unexpected type")!=std::wstring::npos&&reg.count(key)==0&&texts[key]==L"set by policy","a value of another type is left unchanged, not overwritten and later deleted by Undo");texts.clear();}
 // Native controls use the same in-memory registry as the core cases above.
 {const auto screen=fixmere_privacy::screenAccount(),own=fixmere_privacy::ownAccount();const auto slash=own.find(L'\\');check(slash!=std::wstring::npos&&slash>0&&slash+1<own.size(),"Windows names the account this program runs as, with its domain");
  std::printf("this session: the two accounts are %s\n",screen.empty()?"not both known":_wcsicmp(screen.c_str(),own.c_str())?"different":"the same");}
 std::wstring screenName=L"PC\\admin";fixmere_privacy::ownAccount=[]{return std::wstring(L"PC\\Admin");};fixmere_privacy::screenAccount=[&]{return screenName;};
 check(fixmere_privacy::otherAccount().empty(),"the same account in other letters is no warning");screenName.clear();check(fixmere_privacy::otherAccount().empty(),"an unknown account is no warning");
 screenName=L"DOMAIN\\admin";check(!fixmere_privacy::otherAccount().empty(),"the same name in another domain is another account");
 screenName=L"admin";check(fixmere_privacy::otherAccount().empty(),"a Microsoft account is the local account of that name");screenName=L"other";check(!fixmere_privacy::otherAccount().empty(),"another Microsoft account is another account");screenName=L"PC\\admin";
 reg.clear();check(fixmere_privacy::apply({{0,true}},why),"seed last Apply");
 ui::taskDialog=confirm;
 INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES};InitCommonControlsEx(&controls);
 WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=proc;cls.lpszClassName=L"FixmerePrivacyUndoFixture";RegisterClassW(&cls);
 HWND w=CreateWindowW(cls.lpszClassName,L"",WS_OVERLAPPEDWINDOW|WS_VSCROLL,0,0,900,820,nullptr,nullptr,cls.hInstance,nullptr);
 if(!w)return 2;
 {std::wofstream out(fixmere_privacy::journal(),std::ios::binary|std::ios::trunc);
  out<<L"0\t0\t"<<first.key<<L'\t'<<first.name<<L'\n';}
 app.bannerText.clear();sync();
 check(!IsWindowEnabled(app.undo)&&app.bannerText.find(L"older")!=std::wstring::npos,
       "an older Undo record disables the button and explains why");
 check(!fixmere_privacy::undo(why)&&why.find(L"older")!=std::wstring::npos,"direct Undo explains the older record too");
 {std::wofstream out(fixmere_privacy::journal(),std::ios::binary|std::ios::trunc);
  out<<L"Fixmere Privacy 2\n1 0 0 0 "<<first.key<<L'\t'<<first.name<<L'\n';}
 sync();
 check(IsWindowEnabled(app.undo)&&app.bannerText.find(L"older")==std::wstring::npos,
       "a version 2 record enables Undo and clears the old-record explanation");
 SendMessageW(app.toggles[0],BM_CLICK,0,0); // Undo will make this staged On the current state.
 SendMessageW(app.toggles[1],BM_CLICK,0,0); // Unrelated staged Off still needs Apply.
 check(changes()==2,"two choices are staged before Undo");
 refuse=true;SendMessageW(app.undo,BM_CLICK,0,0);refuse=false;
 check(changes()==2&&app.bannerLevel==3&&fixmere_privacy::canUndo(),"a failed Undo reports the failure and keeps both choices staged");
 SendMessageW(app.undo,BM_CLICK,0,0);
 check(app.shown[0]&&wanted(0)&&label(app.status[0])==L"On","Undo satisfies the staged choice on the reverted switch");
 check(app.shown[1]&&!wanted(1)&&label(app.status[1])==L"On → Off after Apply","Undo preserves the unrelated choice and pending chip");
 check(changes()==1&&IsWindowEnabled(app.apply)&&label(app.apply)==L"Apply 1 change","Apply counts the remaining edit");
 SendMessageW(app.toggles[0],BM_CLICK,0,0);
 refusedName=second.name;
 SendMessageW(app.apply,BM_CLICK,0,0);
 check(!app.shown[0]&&!wanted(0)&&app.shown[1]&&!wanted(1)&&changes()==1&&app.bannerLevel==3,
       "partial Apply clears the successful change and keeps the refused change staged");
 refusedName.clear();
 reg[secondKey]=0;
 check(fixmere_privacy::undo(why)&&reg.count(secondKey)&&reg[secondKey]==0,"Undo skips an Apply write that failed");
 for(const auto& value:all[settings].values)reg[std::wstring(value.key)+L"|"+value.name]=0;
 refreshState();sync();
 SendMessageW(app.toggles[settings],BM_CLICK,0,0);
 refusedName=all[settings].values[1].name;
 SendMessageW(app.apply,BM_CLICK,0,0);
 check(app.shown[settings]&&wanted(settings)&&changes()==1&&label(app.status[settings])==L"Retry Apply",
       "a partially written group remains staged even when Windows already shows it as On");
 SendMessageW(w,WM_CLOSE,0,0);
 check(IsWindow(w)&&closePrompt==L"Closing discards pending edits. Changes already applied stay in Windows.",
       "closing after partial Apply explains that applied changes stay in Windows");
 refusedName.clear();SendMessageW(app.apply,BM_CLICK,0,0);
 check(changes()==0&&fixmere_privacy::matches(all[settings],false),"retry finishes the group and clears its pending choice");
 DestroyWindow(w);
 {// Somebody else is signed in: the banner names both accounts in every state; the focus and the screen reader follow Apply.
  const auto shows=[](const wchar_t* part){wchar_t text[1024]{};GetWindowTextW(app.banner,text,1024);return wcsstr(text,part)!=nullptr;};
  reg.clear();app=App{};HWND s=CreateWindowW(cls.lpszClassName,L"",WS_POPUP,-20000,0,900,820,nullptr,nullptr,cls.hInstance,nullptr);check(!shows(L"signed in")&&shows(L"Turn a switch off"),"equal accounts: the banner is as before");DestroyWindow(s);
  screenName=L"PC\\bob";app=App{};s=CreateWindowW(cls.lpszClassName,L"",WS_POPUP|WS_VISIBLE,-20000,0,900,820,nullptr,nullptr,cls.hInstance,nullptr);
  const auto both=[&]{return shows(L"PC\\Admin")&&shows(L"PC\\bob");};check(both()&&bannerLine().find(L"PC\\bob")!=std::wstring::npos,"the banner names both accounts");
  SetActiveWindow(s);SendMessageW(app.toggles[1],BM_CLICK,0,0);check(both(),"also with a pending change");SetFocus(app.apply);
  const auto hook=SetWinEventHook(0x8019,0x8019,nullptr,onLive,GetCurrentProcessId(),0,WINEVENT_OUTOFCONTEXT);listened=app.banner;heard=0;SendMessageW(app.apply,BM_CLICK,0,0);pumpFor(heard);
  check(!IsWindowEnabled(app.apply)&&GetFocus()&&IsWindowEnabled(GetFocus()),"the keyboard works after Apply is disabled");
  check(heard==1&&both()&&spoken(app.banner).find(L"1 change applied")!=std::wstring::npos,"Apply is announced once");UnhookWinEvent(hook);
  SendMessageW(app.toggles[2],BM_CLICK,0,0);check(spoken(app.banner).find(L"pending change")!=std::wstring::npos,"later banner texts are read too");
  DestroyWindow(s);screenName=L"PC\\admin";app=App{};}
 {// A small window: the page follows the focus and a resize, while Apply and Undo stay in view.
  app=App{};HWND s=CreateWindowW(cls.lpszClassName,L"",WS_POPUP|WS_VSCROLL,0,0,700,430,nullptr,nullptr,cls.hInstance,nullptr);
  const HWND page=GetParent(app.toggles.back());
  const auto at=[](HWND child,HWND in){RECT r{};GetWindowRect(child,&r);MapWindowPoints(nullptr,in,reinterpret_cast<POINT*>(&r),2);return r;};
  const auto inside=[&](HWND child,HWND in){RECT v{};GetClientRect(in,&v);const RECT r=at(child,in);return r.top>=0&&r.bottom<=v.bottom;};
  check(GetWindowTextLengthW(app.banner)>0,"the summary has text for screen readers");
  check(!inside(app.toggles.back(),page),"the last switch starts below the window");
  SetFocus(app.toggles.back());check(GetFocus()==app.toggles.back()&&inside(app.toggles.back(),page)&&inside(app.details.back(),page),"Tab brings the focused switch and its description into view");
  check(inside(app.apply,s)&&inside(app.undo,s)&&inside(app.allOff,s),"the action buttons stay visible while the settings scroll");
  SendMessageW(page,WM_VSCROLL,SB_BOTTOM,0);SetWindowPos(s,nullptr,0,0,700,700,SWP_NOMOVE|SWP_NOZORDER);
  const LONG settled=at(app.toggles.back(),page).top;SendMessageW(s,WM_SIZE,0,0);
  check(app.scroll>0&&at(app.toggles.back(),page).top==settled,"after growing the window from the bottom of the page, the controls are where the scroll bar says");
  SetWindowPos(s,nullptr,0,0,900,1300,SWP_NOMOVE|SWP_NOZORDER);
  check(app.scroll==0&&inside(app.banner,page)&&inside(app.toggles.back(),page),"a taller window shows the page from its top");
  DestroyWindow(s);app=App{};}
 reg.clear();
 check(fixmere_privacy::apply({{0,true}},why),"seed the Undo record before lock contention");
 const auto path=fixmere_privacy::journal();
 const auto lockPath=path+L".lock";
 const auto record=[&]{
  std::ifstream in(path,std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in),{});
 };
 const auto savedRecord=record();
 const auto savedReg=reg;
 HANDLE transaction=CreateFileW(lockPath.c_str(),GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
 check(transaction!=INVALID_HANDLE_VALUE&&!savedRecord.empty(),"hold the journal lock with an Undo record present");
 if(transaction!=INVALID_HANDLE_VALUE){
  const auto mockRead=fixmere_privacy::read;
  unsigned reads=0;
  fixmere_privacy::read=[&](const std::wstring& k,const std::wstring& n,DWORD& value){++reads;return mockRead(k,n,value);};
  const std::wstring busy=L"Another Fixmere Privacy window is applying or undoing changes.";
  why.clear();
  const auto started=GetTickCount64();
  check(!fixmere_privacy::apply({{1,true}},why)&&why==busy,"Apply reports journal lock contention");
  check(GetTickCount64()-started>=100,"Apply waits briefly before reporting contention");
  why.clear();
  check(!fixmere_privacy::undo(why)&&why==busy,"Undo reports journal lock contention");
  check(reads==0&&reg==savedReg&&record()==savedRecord&&!std::filesystem::exists(path+L".pending"),
        "lock contention leaves the registry and journal untouched");
  fixmere_privacy::read=mockRead;
  CloseHandle(transaction);
 }
 check(fixmere_privacy::undo(why)&&!reg.count(firstKey)&&!fixmere_privacy::canUndo(),"Undo succeeds after the journal lock is released");
 std::error_code ignored;std::filesystem::remove_all(root,ignored);
 std::printf("%s Fixmere Privacy core and native Undo: %d failures\n",failures?"FAIL":"PASS",failures);return failures?1:0;}
