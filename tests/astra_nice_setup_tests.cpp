#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstring>
#include <map>
#include <string>
#include <vector>

/* Keep the bridge's registration calls isolated while using real files and a real old tool process. */
namespace registry_fixture {
using Key=std::map<std::wstring,std::vector<BYTE>>;
static std::map<std::wstring,Key> keys;
static LSTATUS open(HKEY hive,LPCWSTR path,DWORD reserved,REGSAM access,PHKEY out){
 if(hive!=HKEY_CURRENT_USER)return RegOpenKeyExW(hive,path,reserved,access,out);
 const auto found=keys.find(path);
 if(found==keys.end())return ERROR_FILE_NOT_FOUND;
 *out=reinterpret_cast<HKEY>(&found->second);
 return ERROR_SUCCESS;
}
static LSTATUS create(HKEY hive,LPCWSTR path,DWORD reserved,LPWSTR name,DWORD options,REGSAM access,
                      LPSECURITY_ATTRIBUTES attributes,PHKEY out,LPDWORD disposition){
 if(hive!=HKEY_CURRENT_USER)
  return RegCreateKeyExW(hive,path,reserved,name,options,access,attributes,out,disposition);
 *out=reinterpret_cast<HKEY>(&keys[path]);
 return ERROR_SUCCESS;
}
static Key* fixture(HKEY key){
 for(auto& pair:keys)if(reinterpret_cast<HKEY>(&pair.second)==key)return &pair.second;
 return nullptr;
}
static LSTATUS set(HKEY key,LPCWSTR name,DWORD reserved,DWORD type,const BYTE* value,DWORD length){
 if(auto* data=fixture(key)){(*data)[name]={value,value+length};return ERROR_SUCCESS;}
 return RegSetValueExW(key,name,reserved,type,value,length);
}
static LSTATUS get(HKEY key,LPCWSTR subkey,LPCWSTR name,DWORD flags,LPDWORD type,PVOID value,LPDWORD length){
 if(auto* data=fixture(key)){
  const auto found=data->find(name);
  if(found==data->end())return ERROR_FILE_NOT_FOUND;
  if(*length<found->second.size())return ERROR_MORE_DATA;
  *length=DWORD(found->second.size());
  memcpy(value,found->second.data(),*length);
  return ERROR_SUCCESS;
 }
 return RegGetValueW(key,subkey,name,flags,type,value,length);
}
static LSTATUS removeKey(HKEY hive,LPCWSTR path,REGSAM access,DWORD reserved){
 if(hive==HKEY_CURRENT_USER)return keys.erase(path)?ERROR_SUCCESS:ERROR_FILE_NOT_FOUND;
 return RegDeleteKeyExW(hive,path,access,reserved);
}
static LSTATUS removeValue(HKEY key,LPCWSTR name){
 if(auto* data=fixture(key))return data->erase(name)?ERROR_SUCCESS:ERROR_FILE_NOT_FOUND;
 return RegDeleteValueW(key,name);
}
static LSTATUS close(HKEY key){return fixture(key)?ERROR_SUCCESS:RegCloseKey(key);}
}
#define RegOpenKeyExW registry_fixture::open
#define RegCreateKeyExW registry_fixture::create
#define RegSetValueExW registry_fixture::set
#define RegGetValueW registry_fixture::get
#define RegDeleteKeyExW registry_fixture::removeKey
#define RegDeleteValueW registry_fixture::removeValue
#define RegCloseKey registry_fixture::close
#define FAST_UI_TEST
#include "../src/fast_bootstrap.cpp"
#include <cstdio>

static bool keepPreviousUninstallTogether(){
 namespace fs=std::filesystem;
 const auto folder=fs::temp_directory_path()/(L"PreviousSetup-"+std::to_wstring(GetCurrentProcessId()));
 if(!fs::create_directory(folder))return false;
 const auto* oldUninstaller=L"Uninstall Waymark.exe";
 const std::vector<std::wstring> metadata{oldUninstaller,setup::previousFileList};
 const auto exe=folder/oldUninstaller, list=folder/setup::previousFileList;
 const bool made=install_plan::writeNew(exe.native(),"fixture")&&install_plan::writeNew(list.native(),"ownership");
 secure_launch::Handle lock(CreateFileW(exe.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));
 bool blocked=false;
 {
  install_plan::FinalRemoval final;
  blocked=!final.open(folder.native(),metadata,oldUninstaller,setup::previousFileList);
 }
 const bool preserved=made&&lock&&blocked&&fs::exists(exe)&&fs::exists(list);
 lock.reset();
 bool removed=false;
 {
  install_plan::FinalRemoval final;
  removed=final.open(folder.native(),metadata,oldUninstaller,setup::previousFileList)&&final.remove();
 }
 const bool gone=removed&&!fs::exists(exe)&&!fs::exists(list);
 fs::remove_all(folder);
 return preserved&&gone;
}

static bool deferredPreviousCleanup(){
 namespace fs=std::filesystem;
 const auto scratch=fs::temp_directory_path()/(L"PreviousCleanup-"+std::to_wstring(GetCurrentProcessId()));
 setup::testRoot=setup::root=(scratch/L"Fixmere").native();
 const auto previous=setup::previousDefault();
 const auto state=setup::previousState();
 const auto menu=setup::previousMenu(), desk=setup::desktop();
 fs::create_directories(previous);
 fs::create_directories(menu);
 fs::create_directories(desk);
 const auto oldTool=previous+L"\\WayDisk.exe", oldLink=menu+L"\\WayDisk.lnk", oldDesk=desk+L"\\Waymark.lnk";
 const auto owned=previous+L"\\owned.txt";
 const auto ownership=previous+L"\\"+setup::previousFileList;
 const auto setLegacy=[&]{
  HKEY key{};
  if(RegCreateKeyExW(state.hive,state.previous.c_str(),0,nullptr,0,KEY_SET_VALUE,nullptr,&key,nullptr)!=ERROR_SUCCESS)
   return false;
  const auto status=RegSetValueExW(key,L"InstallLocation",0,REG_SZ,reinterpret_cast<const BYTE*>(previous.c_str()),
                                   DWORD((previous.size()+1)*sizeof(wchar_t)));
  RegCloseKey(key);
  return status==ERROR_SUCCESS;
 };
 wchar_t self[32768]{};
 GetModuleFileNameW(nullptr,self,_countof(self));
 bool ok=true;
 const auto check=[&](bool passed,const char* message){if(!passed){std::puts(message);ok=false;}};
 check(setLegacy()&&setup::registration(L"",0)&&CopyFileW(self,oldTool.c_str(),TRUE)&&
       install_plan::writeList(ownership,{L"owned.txt"})&&install_plan::writeNew(owned,"owned fixture")&&
       install_plan::writeNew(oldLink,"fixture")&&install_plan::writeNew(oldDesk,"fixture"),
       "Seed the isolated old registration, ownership list and shortcuts.");
 STARTUPINFOW startup{sizeof(startup)};
 PROCESS_INFORMATION info{};
 /* The child must reach wmain before the fixture can exercise cleanup of a running installation. */
 const auto eventName=L"Local\\Fixmere-PreviousCleanup-"+std::to_wstring(GetCurrentProcessId());
 secure_launch::Handle ready(CreateEventW(nullptr,TRUE,FALSE,eventName.c_str()));
 std::wstring command=L"\""+oldTool+L"\" --hold-legacy "+eventName;
 check(ready&&CreateProcessW(oldTool.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,previous.c_str(),&startup,&info),
       "Start a process from the old installation.");
 secure_launch::Handle process(info.hProcess),thread(info.hThread);
 const HANDLE startupWait[]{process.value,ready.value};
 if(!process||WaitForMultipleObjects(_countof(startupWait),startupWait,FALSE,10000)!=WAIT_OBJECT_0+1){
  if(process){
   DWORD code=0;
   if(GetExitCodeProcess(process.value,&code))std::printf("Fixture child exit code: 0x%08lX.\n",code);
   TerminateProcess(process.value,1);
   WaitForSingleObject(process.value,10000);
  }
  std::puts("The old tool fixture did not signal readiness.");
  registry_fixture::keys.clear();
  fs::remove_all(scratch);
  setup::testRoot.clear();
  return false;
 }
 HKEY unusedLegacyKey{};
 setup::finishPreviousIntegration(true);
 check(setup::cleanupWarning.empty()&&!fs::exists(oldLink)&&!fs::exists(oldDesk)&&
       RegOpenKeyExW(state.hive,state.previous.c_str(),0,KEY_QUERY_VALUE,&unusedLegacyKey)==ERROR_FILE_NOT_FOUND,
       "The upgrade removes old integration while the tool runs.");
 if(unusedLegacyKey)RegCloseKey(unusedLegacyKey);
 /* Keep the running image off the ownership list so Windows file locks cannot mask a missed process. */
 for(int retry=0;retry<2;++retry){
  const bool done=state.retry(previous,false);
  check(WaitForSingleObject(process.value,0)==WAIT_TIMEOUT&&!done&&fs::exists(oldTool)&&fs::exists(owned)&&
        registry_fixture::keys.at(state.current).count(legacy_install::pendingValue)==1,
        "Each retry leaves the busy folder, owned file and pending record intact.");
 }
 check(install_plan::writeList(ownership,{L"WayDisk.exe",L"owned.txt"}),"Record the tool for the idle retry.");
 if(process){TerminateProcess(process.value,0);check(WaitForSingleObject(process.value,10000)==WAIT_OBJECT_0,"Stop the fixture tool.");}
 check(state.retry(previous,false)&&!fs::exists(previous)&&
       !registry_fixture::keys.at(state.current).count(legacy_install::pendingValue),
       "The next start removes the idle folder and clears its pending record.");

 const auto outside=(scratch/L"Elsewhere").native();
 fs::create_directories(outside);
 const auto unowned=outside+L"\\keep.txt";
 check(install_plan::writeNew(unowned,"test data")&&
       install_plan::writeList(outside+L"\\"+setup::previousFileList,{L"keep.txt"})&&
       state.record(outside)&&!state.retry(previous,false)&&fs::exists(unowned),
       "A recorded path outside the permitted root is refused.");
 fs::create_directories(previous);
 const auto kept=previous+L"\\report.txt";
 check(install_plan::writeNew(kept,"user report")&&install_plan::writeNew(oldTool,"fixture")&&
       install_plan::writeList(previous+L"\\"+setup::previousFileList,{L"..\\Elsewhere\\keep.txt"})&&
       state.record(previous)&&!state.retry(previous,false)&&fs::exists(unowned)&&fs::exists(oldTool),
       "The ownership list cannot escape the old root.");
 check(install_plan::writeList(previous+L"\\"+setup::previousFileList,{L"WayDisk.exe"})&&
       state.retry(previous,false)&&!fs::exists(oldTool)&&fs::exists(kept),
       "Only files confirmed by the old ownership list are removed.");
 const auto junction=previous+L"\\Linked";
 const auto commandLink=L"cmd.exe /d /c mklink /J \""+junction+L"\" \""+outside+L"\" >nul";
 check(_wsystem(commandLink.c_str())==0&&
       install_plan::writeList(previous+L"\\"+setup::previousFileList,{L"Linked\\keep.txt"})&&
       state.record(previous)&&!state.retry(previous,false)&&fs::exists(unowned),
       "An owned path through a junction cannot reach an outside file.");
 check(install_plan::writeList(previous+L"\\"+setup::previousFileList,{L"WayDisk.exe"})&&
       install_plan::writeNew(oldTool,"fixture")&&state.retry(previous,false)&&
       fs::exists(junction)&&fs::exists(unowned)&&!fs::exists(oldTool),
       "An unrelated junction stays in place while owned files are removed.");
 check(RemoveDirectoryW(junction.c_str())!=FALSE,"Remove only the fixture junction.");
 registry_fixture::keys.clear();
 fs::remove_all(scratch);
 setup::testRoot.clear();
 return ok;
}

static bool quietHomeRequests(){
 const std::wstring previousDefault=L"C:\\Program Files\\Waymark";
 const std::wstring custom=L"D:\\Tools";
 const std::wstring currentDefault=L"C:\\Program Files\\Fixmere";
 bool ok=true;
 const auto check=[&](bool expected,bool requested,const std::wstring& root,bool previous,
                      const std::wstring& oldRoot,const char* message){
  if(setup::quietHomeRequested(requested,root,previous,oldRoot)==expected)return;
  std::puts(message);ok=false;
 };
 check(true,false,previousDefault,true,previousDefault,"The 0.9.9.5 updater can restart after a default bridge upgrade.");
 check(true,false,custom,true,custom,"The 0.9.9.5 updater can restart after a custom upgrade in place.");
 check(true,true,{},true,previousDefault,"A Home launch request works from the new default root.");
 check(true,true,currentDefault,false,{},"A Home launch request works for an upgrade in place.");
 check(true,true,{},false,{},"A Home launch request works for a fresh quiet install.");
 check(false,false,{},true,previousDefault,"Quiet Setup alone stays silent during a bridge upgrade.");
 check(false,false,{},false,{},"Quiet Setup alone stays silent on a fresh install.");
 check(false,false,currentDefault,true,previousDefault,"A different explicit root does not imply a legacy updater launch.");
 check(false,false,custom,false,custom,"A legacy root argument must match a valid registration.");
 return ok;
}

/* Setup outside Program Files: a folder that somebody else filled is refused, an empty one is made anew. */
static bool folderOfSomebodyElse(){
 namespace fs=std::filesystem;
 HANDLE raw=nullptr;
 if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&raw))return false;
 const secure_launch::Handle token(raw);
 TOKEN_ELEVATION elevation{};DWORD bytes=0;
 BYTE user[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
 if(!GetTokenInformation(raw,TokenElevation,&elevation,sizeof(elevation),&bytes)||
    !GetTokenInformation(raw,TokenUser,user,sizeof(user),&bytes))return false;
 if(!elevation.TokenIsElevated){std::puts("SKIP the install folder checks: they need an administrator terminal.");return true;}
 const auto own=[](const fs::path& path,PSID sid){
  return SetNamedSecurityInfoW(const_cast<wchar_t*>(path.c_str()),SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,sid,nullptr,nullptr,nullptr)==ERROR_SUCCESS;
 };
 const auto isProtected=[](const fs::path& path){
  const auto folder=secure_launch::DirectoryChain::openDirectory(path.native(),READ_CONTROL);
  return folder&&secure_launch::protectedObject(folder.value,true);
 };
 const PSID me=reinterpret_cast<TOKEN_USER*>(user)->User.Sid;
 BYTE admins[SECURITY_MAX_SID_SIZE]{};bytes=sizeof(admins);
 const auto scratch=fs::temp_directory_path()/(L"SetupFolder-"+std::to_wstring(GetCurrentProcessId()));
 const auto root=scratch/L"Fixmere", tools=root/L"Apps", tool=tools/L"tool.exe";
 bool ok=true;
 const auto check=[&](bool passed,const char* message){if(!passed){std::puts(message);ok=false;}};
 secure_launch::DirectoryChain held;
 check(CreateWellKnownSid(WinBuiltinAdministratorsSid,nullptr,admins,&bytes)&&fs::create_directories(root)&&own(root,me)&&!isProtected(root),
       "Seed an empty folder that belongs to a user.");
 check(setup::holdInstall(root.native(),held,true,ok)&&!ok,"The folder of a user is held, but is not safe.");ok=true;
 check(setup::takeFolder(root.native(),held)&&isProtected(root),"An empty folder is made anew for Administrators.");
 held=secure_launch::DirectoryChain();
 fs::create_directories(tools);
 check(install_plan::writeNew(tool.native(),"tool")&&install_plan::writeList((root/install_plan::fileList).native(),{L"Apps\\tool.exe"})&&
       own(tools,admins)&&own(tool,admins)&&own(root/install_plan::fileList,admins)&&own(root,me),"Seed an install made by an administrator.");
 check(setup::takeFolder(root.native(),held)&&isProtected(root)&&fs::exists(tool),"An older install that belongs to Administrators is updated.");
 check(own(tools,me)&&!setup::takeFolder(root.native(),held)&&!setup::note.empty()&&fs::exists(tool),"A subfolder of a user is refused and kept.");
 check(own(tools,admins)&&own(tool,me)&&!setup::takeFolder(root.native(),held),"A program of a user is refused.");
 bool safe=true;
 check(setup::holdInstall(root.native(),held,false,safe)&&!safe,"Uninstall can still open such a folder.");
 held=secure_launch::DirectoryChain();setup::note.clear();
 std::error_code error;fs::remove_all(scratch,error);
 return ok;
}

int wmain(int argc,wchar_t** argv){
 if(argc==3&&!wcscmp(argv[1],L"--hold-legacy")){
  secure_launch::Handle ready(OpenEventW(EVENT_MODIFY_STATE,FALSE,argv[2]));
  if(!ready||!SetEvent(ready.value))return 1;
  Sleep(INFINITE);
  return 0;
 }
 setup::removing=true;native=sizeof(void*)==8?2:1;setup::root=L"C:\\Fixture\\Fixmere";
 if(argc>1&&!wcscmp(argv[1],L"--preview")){
  if(!setup::Build())return 1;
  EnableWindow(setup::primary,FALSE);
  ShowWindow(setup::win,SW_SHOWNORMAL);
  MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){
   if(!IsDialogMessageW(setup::win,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}
  }
  return 0;
 }
 if(!setup::Build())return 1;
 wchar_t checkbox[100]{},note[100]{};
 GetDlgItemTextW(setup::win,35,checkbox,_countof(checkbox));
 GetDlgItemTextW(setup::win,37,note,_countof(note));
 const bool ok=!wcscmp(checkbox,L"Also forget Fixmere settings and saved folder locations")&&
               !wcscmp(note,L"Findings, repair history and downloaded driver packs are kept.");
 DestroyWindow(setup::win);ui::cleanup();
 if(!ok)std::puts("Uninstall should describe the settings removal and retained records.");
 const bool launch=quietHomeRequests(), folder=folderOfSomebodyElse();
 return ok&&folder&&keepPreviousUninstallTogether()&&launch&&deferredPreviousCleanup()?0:1;
}
