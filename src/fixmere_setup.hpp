// Fixmere Setup and its uninstaller, built from fast_bootstrap.cpp (FAST_SETUP / FAST_UNINSTALL). Setup unpacks and
// verifies every tool for this computer once, so the installed edition starts straight from Program Files with no
// unpacking. The uninstaller removes exactly the files Setup listed; images, reports and logs are never touched.
#include "native_ui.hpp"
#include "fixmere_local.hpp"
#include "legacy_install_cleanup.hpp"
#include "home_updates.hpp"
#include "../resources/publisher_identity.hpp"
#include <shlobj.h>
#include <tlhelp32.h>
#include <shobjidl.h>
#include <aclapi.h>
#include <sddl.h>
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"uuid.lib")
namespace setup {
using legacy_install::SetupLock;
using legacy_install::previousFileList;
static HWND win,titleText,subText,banner,pathLabel,pathBox,changeButton,startBox,desktopBox,openBox,settingsBox,delaysBox,retainedText,listText,primary,secondary;
static int phase=0; /* 0 choose, 1 working, 2 finished */static int tone=2;static std::wstring note,root,testRoot;static bool quiet=false,removing=false,succeeded=false;
static bool finishing=false,retryIntegration=false,recovered=false,wrongFolder=false; // wrongFolder: nothing was started, another folder can be entered
static unsigned long long installedBytes=0;
static std::wstring cleanupWarning,stagedWorker;
static bool workerCleanupReady=false;
static void Announce(int level,const std::wstring&text);
// The folder as typed: no surrounding blanks and no trailing backslash (a drive root such as C:\ is kept).
static std::wstring CleanFolder(std::wstring p){const wchar_t*blank=L" \t";p.erase(0,p.find_first_not_of(blank));p.erase(p.find_last_not_of(blank)+1);while(p.size()>3&&(p.back()==L'\\'||p.back()==L' '||p.back()==L'.'))p.pop_back();return p;}
// A folder picked in the browse dialog becomes <folder>\Fixmere, unless the technician picked a folder that is already called Fixmere.
static std::wstring InstallFolder(std::wstring chosen){chosen=CleanFolder(chosen);if(!chosen.empty()&&chosen.back()==L'\\')chosen.pop_back();const std::wstring leaf=chosen.substr(chosen.find_last_of(L'\\')+1);return !_wcsicmp(leaf.c_str(),L"Fixmere")?chosen:chosen+L"\\Fixmere";}
static std::wstring known(REFKNOWNFOLDERID id){PWSTR p=nullptr;std::wstring out;if(SUCCEEDED(SHGetKnownFolderPath(id,0,nullptr,&p)))out=p;CoTaskMemFree(p);return out;}
// Program Files gives standard users read and run only. A folder elsewhere (D:\Fixmere) inherits the drive's access list,
// where Authenticated Users can usually modify files, so the tools that run as administrator could be replaced.
static bool UnderProgramFiles(const std::wstring&p){wchar_t w[MAX_PATH]{};std::vector<std::wstring> roots{known(FOLDERID_ProgramFiles),known(FOLDERID_ProgramFilesX86)};
 if(GetEnvironmentVariableW(L"ProgramW6432",w,MAX_PATH))roots.push_back(w);
 for(auto&r:roots)if(!r.empty()&&p.size()>r.size()&&p[r.size()]==L'\\'&&!_wcsnicmp(p.c_str(),r.c_str(),r.size()))return true;return false;}
// Owner Administrators; SYSTEM and Administrators full control; Users read and run; nothing inherited from the drive.
static bool Protect(const std::wstring&p){PSECURITY_DESCRIPTOR sd=nullptr;if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"O:BAD:PAI(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1200a9;;;BU)",SDDL_REVISION_1,&sd,nullptr))return false;
 PSID owner=nullptr;BOOL ownerDefault=FALSE,present=FALSE,daclDefault=FALSE;PACL dacl=nullptr;DWORD e=ERROR_INVALID_SECURITY_DESCR;
 if(GetSecurityDescriptorOwner(sd,&owner,&ownerDefault)&&GetSecurityDescriptorDacl(sd,&present,&dacl,&daclDefault)&&present)
  e=SetNamedSecurityInfoW(const_cast<wchar_t*>(p.c_str()),SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION|PROTECTED_DACL_SECURITY_INFORMATION,owner,nullptr,dacl,nullptr);
 LocalFree(sd);return e==ERROR_SUCCESS;}
// An existing folder is only taken over when it is empty or holds an earlier Fixmere install (its file list).
// .fixmere-uninstall-{GUID}.exe, the copy an uninstall leaves for the next restart.
static bool StagedUninstaller(const wchar_t* name){
 if(wcslen(name)!=61||_wcsnicmp(name,L".fixmere-uninstall-",19)||_wcsicmp(name+57,L".exe"))return false;
 GUID id{};return SUCCEEDED(IIDFromString(std::wstring(name+19,38).c_str(),&id));}
// A Fixmere folder, or one that holds nothing but staged uninstaller copies.
static bool OnlyStaged(const std::wstring&p){
 WIN32_FIND_DATAW d{};HANDLE f=FindFirstFileW((p+L"\\*").c_str(),&d);if(f==INVALID_HANDLE_VALUE)return true;bool only=true;
 do{if(wcscmp(d.cFileName,L".")&&wcscmp(d.cFileName,L"..")&&!StagedUninstaller(d.cFileName)){only=false;break;}}while(FindNextFileW(f,&d));FindClose(f);return only;}
static bool EmptyOrFixmere(const std::wstring&p,const std::wstring&listName){if(GetFileAttributesW((p+L"\\"+listName).c_str())!=INVALID_FILE_ATTRIBUTES)return true;
 WIN32_FIND_DATAW d{};HANDLE f=FindFirstFileW((p+L"\\*").c_str(),&d);if(f==INVALID_HANDLE_VALUE)return true;bool empty=true;
 do{if(wcscmp(d.cFileName,L".")&&wcscmp(d.cFileName,L"..")){empty=false;break;}}while(FindNextFileW(f,&d));FindClose(f);return empty;}
// --test-root keeps everything (files, Apps & features entry, shortcuts) inside a test folder and this user's registry.
static HKEY registryRoot(){return testRoot.empty()?HKEY_LOCAL_MACHINE:HKEY_CURRENT_USER;}
static std::wstring registryKey(){return testRoot.empty()?legacy_install::currentRegistration:
 L"Software\\Fixmere\\SetupTest\\Uninstall\\Fixmere-"+std::to_wstring(std::hash<std::wstring>{}(testRoot));}
static REGSAM view(){return testRoot.empty()&&native==2?KEY_WOW64_64KEY:0;}
enum class RegistrationOwner { Missing, Here, Elsewhere, Unknown };
static legacy_install::Registration previousState(){
#ifdef FAST_UI_TEST
 if(!testRoot.empty())return {registryRoot(),registryKey(),registryKey()+L"-Waymark",view()};
#endif
 return legacy_install::machineRegistration(native==2);
}
static RegistrationOwner registeredFolder(std::wstring& recorded,bool previous=false){
 HKEY key{};
 const auto opened=RegOpenKeyExW(registryRoot(),previous?previousState().previous.c_str():registryKey().c_str(),0,KEY_QUERY_VALUE|view(),&key);
 if(install_plan::absent(opened))return RegistrationOwner::Missing;
 if(opened!=ERROR_SUCCESS)return RegistrationOwner::Unknown;
 wchar_t folder[MAX_PATH]{};
 DWORD bytes=sizeof(folder);
 const auto read=RegGetValueW(key,nullptr,L"InstallLocation",RRF_RT_REG_SZ,nullptr,folder,&bytes);
 RegCloseKey(key);
 if(read!=ERROR_SUCCESS)return RegistrationOwner::Unknown;
 recorded=CleanFolder(folder);
 if(recorded.size()<4||recorded[1]!=L':'||recorded[2]!=L'\\'||checked_tools::fullPath(recorded)!=recorded)
  return RegistrationOwner::Unknown;
 return RegistrationOwner::Here;
}
static RegistrationOwner registrationOwner(){
 std::wstring recorded;
 const auto state=registeredFolder(recorded);
 if(state!=RegistrationOwner::Here)return state;
 if(CompareStringOrdinal(recorded.c_str(),-1,root.c_str(),-1,TRUE)==CSTR_EQUAL)return RegistrationOwner::Here;
 const auto id=[](const std::wstring& path,FILE_ID_INFO& info){
  const HANDLE folderHandle=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                                        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
  if(folderHandle==INVALID_HANDLE_VALUE)return false;
  const bool ok=GetFileInformationByHandleEx(folderHandle,FileIdInfo,&info,sizeof(info))!=FALSE;
  CloseHandle(folderHandle);
  return ok;
 };
 FILE_ID_INFO registered{},chosen{};
 if(id(recorded,registered)&&id(root,chosen)&&registered.VolumeSerialNumber==chosen.VolumeSerialNumber&&
    !memcmp(&registered.FileId,&chosen.FileId,sizeof(chosen.FileId)))return RegistrationOwner::Here;
 return RegistrationOwner::Elsewhere;
}
static bool canRegisterHere(){
 switch(registrationOwner()){
 case RegistrationOwner::Missing:case RegistrationOwner::Here:return true;
 case RegistrationOwner::Elsewhere:{
  std::wstring recorded;
  registeredFolder(recorded);
  wrongFolder=true;note=L"Fixmere is registered in "+recorded+L". Use that folder or Uninstall Fixmere from Apps & features first.";break;}
 case RegistrationOwner::Unknown:
  note=L"Setup could not check Fixmere's Apps & features entry. Repair or remove the existing entry before trying again.";break;
 }
 return false;
}
static std::wstring startMenu(){const auto programs=known(FOLDERID_CommonPrograms);return !testRoot.empty()?testRoot+L"-StartMenu\\Fixmere":programs.empty()?L"":programs+L"\\Fixmere";}
static std::wstring desktop(){return testRoot.empty()?known(FOLDERID_PublicDesktop):testRoot+L"-Desktop";}
static std::wstring defaultRoot(){
 if(!testRoot.empty())return testRoot;
 return legacy_install::defaultRoot(native==2,L"Fixmere");
}
static std::wstring previousDefault(){
#ifdef FAST_UI_TEST
 if(!testRoot.empty())return testRoot+L"-Waymark";
#endif
 return testRoot.empty()?legacy_install::defaultRoot(native==2,L"Waymark"):std::wstring();
}
static bool registeredPrevious(std::wstring& previous){
#ifndef FAST_UI_TEST
 if(!testRoot.empty())return false;
#endif
 return registeredFolder(previous,true)==RegistrationOwner::Here;
}
static std::wstring previousMenu(){
 const auto menu=startMenu();
 return menu.empty()?menu:menu.substr(0,menu.find_last_of(L'\\')+1)+L"Waymark";
}
static bool cleanPreviousIntegration(){
 const auto menu=previousMenu(),desk=desktop();
 const auto remove=[](const std::wstring& path){
  return DeleteFileW(path.c_str())||install_plan::absent(GetLastError());
 };
 bool ok=true;
 if(!menu.empty()&&install_plan::entry(menu)==install_plan::Entry::Directory){
  for(const auto* name:{L"Waymark",L"WayDisk",L"Windows Recovery",L"WayNet",L"WayFile",L"Waymark File Manager",
                        L"Disk Image and Clone",L"Network Rescue",L"Waymark Support Tools",L"Uninstall Waymark"})
   ok=remove(menu+L"\\"+name+L".lnk")&&ok;
  RemoveDirectoryW(menu.c_str());
 }
 if(!desk.empty())ok=remove(desk+L"\\Waymark.lnk")&&ok;
 if(!ok)return false;
 const auto status=RegDeleteKeyExW(registryRoot(),previousState().previous.c_str(),view(),0);
 return status==ERROR_SUCCESS||install_plan::absent(DWORD(status));
}
static bool fixtureMayWrite(){
#ifdef FAST_UI_TEST
 return !testRoot.empty();
#else
 if(testRoot.empty())return false;
 HANDLE raw=nullptr;
 if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&raw))return false;
 secure_launch::Handle token(raw);
 TOKEN_ELEVATION elevation{};DWORD bytes=0;
 return GetTokenInformation(raw,TokenElevation,&elevation,sizeof(elevation),&bytes)&&!elevation.TokenIsElevated;
#endif
}
static bool protectedInstall(const std::wstring& path,secure_launch::DirectoryChain& held,bool create=false){
 if(fixtureMayWrite())return (!create||Directory(path))&&held.open(path);
 if(path.size()<4||GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return false;
 if(held.open(path,READ_CONTROL))return secure_launch::protectedChain(held);
 if(!create||install_plan::entry(path)!=install_plan::Entry::Missing)return false;
 const auto edge=path.find_last_of(L'\\');
 const auto parent=path.substr(0,edge==2?3:edge);
 secure_launch::DirectoryChain ancestors;
 if(!ancestors.open(parent,READ_CONTROL))return false;
 for(const auto& component:ancestors.parents)
  if(!secure_launch::protectedObject(component.value,false))return false;
 return secure_launch::createProtectedDirectory(path)&&held.open(path,READ_CONTROL)&&
        secure_launch::protectedChain(held);
}
static bool protectedContents(const std::wstring& path){
 WIN32_FIND_DATAW entry{};
 HANDLE search=FindFirstFileW((path+L"\\*").c_str(),&entry);
 if(search==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
 bool safe=true;
 do{
  if(!wcscmp(entry.cFileName,L".")||!wcscmp(entry.cFileName,L".."))continue;
  if(entry.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT){safe=false;break;}
  const auto child=path+L"\\"+entry.cFileName;
  const bool directory=(entry.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
  auto file=directory?secure_launch::DirectoryChain::openDirectory(child,READ_CONTROL):
      secure_launch::Handle(CreateFileW(child.c_str(),READ_CONTROL,FILE_SHARE_READ|FILE_SHARE_WRITE,
                         nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
  safe=file&&secure_launch::protectedObject(file.value,true,directory)&&
       (!directory||protectedContents(child));
 }while(safe&&FindNextFileW(search,&entry));
 safe=safe&&GetLastError()==ERROR_NO_MORE_FILES;
 FindClose(search);
 return safe;
}
/* Holds the install folder; safe says whether it and every folder above it are protected. An unprotected folder is held as it is. */
static bool holdInstall(const std::wstring& path,secure_launch::DirectoryChain& held,bool create,bool& safe){
 safe=protectedInstall(path,held,create)&&(fixtureMayWrite()||protectedContents(path));
 if(safe)return true;
 held=secure_launch::DirectoryChain();
 return (!create||Directory(path))&&held.open(path);
}
/* Outside Program Files the folder may have been prepared by somebody else. An empty one is made anew. One with files must
   already belong to Administrators inside: an owner can always change the rights again. */
static bool takeFolder(const std::wstring& path,secure_launch::DirectoryChain& held){
 held=secure_launch::DirectoryChain();
 const bool empty=RemoveDirectoryW(path.c_str())!=FALSE;
 if((!empty&&GetLastError()!=ERROR_DIR_NOT_EMPTY)||(empty&&!secure_launch::createProtectedDirectory(path))||
    !held.open(path)||!Protect(path)){
  note=L"Setup could not limit who can change the install folder. Choose another folder, or Program Files.";return false;
 }
 if(protectedContents(path))return true;
 note=L"Files in the install folder may belong to another user. Choose a new or empty folder, or Program Files.";return false;
}
static bool handoffPreviousInstall(){
 std::wstring oldRoot;
 if(!registeredPrevious(oldRoot))return true;
 if(checked_tools::equal(oldRoot,root))
  return install_plan::entry(root+L"\\.waymark-setup")==install_plan::Entry::Missing&&cleanPreviousIntegration();
 if(!checked_tools::equal(oldRoot,previousDefault())||!checked_tools::equal(root,defaultRoot()))return true;
 return previousState().record(oldRoot)&&cleanPreviousIntegration();
}
static bool retryPreviousInstall(){
 const auto expected=previousDefault();
 return expected.empty()||previousState().retry(expected,!fixtureMayWrite());
}
static void finishPreviousIntegration(bool replacing){
 if(!replacing)return;
 if(!handoffPreviousInstall()){
  cleanupWarning=L"Fixmere installed. Run Setup again to finish removing the previous registration and shortcuts.";
  note=cleanupWarning;
 }
 retryPreviousInstall();
}
static const wchar_t*target(const install_plan::Shortcut&s){return native==1?s.x86:s.x64;}
static bool checked(HWND box){return SendMessageW(box,BM_GETCHECK,0,0)==BST_CHECKED;}
static bool link(const std::wstring&file,const std::wstring&to,const std::wstring&about){IShellLinkW*l=nullptr;if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&l))))return false;
 IPersistFile*f=nullptr;const bool ok=SUCCEEDED(l->SetPath(to.c_str()))&&SUCCEEDED(l->SetWorkingDirectory(Parent(to).c_str()))&&
  SUCCEEDED(l->SetDescription(about.c_str()))&&SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&f)))&&SUCCEEDED(f->Save(file.c_str(),TRUE));if(f)f->Release();l->Release();return ok;}

static bool writeRegistration(HKEY k,const std::wstring& uninstaller,unsigned long long bytes,
                              decltype(&RegSetValueExW) setValue=RegSetValueExW){
 bool ok=true;
 auto text=[&](const wchar_t*name,const std::wstring&v){ok&=setValue(k,name,0,REG_SZ,reinterpret_cast<const BYTE*>(v.c_str()),DWORD((v.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;};
 auto number=[&](const wchar_t*name,DWORD v){ok&=setValue(k,name,0,REG_DWORD,reinterpret_cast<const BYTE*>(&v),sizeof(v))==ERROR_SUCCESS;};
 SYSTEMTIME t{};GetLocalTime(&t);wchar_t date[16];swprintf_s(date,L"%04u%02u%02u",t.wYear,t.wMonth,t.wDay);
 text(L"DisplayName",L"Fixmere");text(L"DisplayVersion",FIXMERE_VERSION_TEXT);text(L"Publisher",FIXMERE_PUBLISHER_TEXT);
#ifndef FIXMERE_PRIVATE_IDENTITY
 text(L"HelpLink",L"https://github.com/" FIXMERE_PUBLIC_REPOSITORY);text(L"URLInfoAbout",L"https://github.com/" FIXMERE_PUBLIC_REPOSITORY);text(L"URLUpdateInfo",L"https://github.com/" FIXMERE_PUBLIC_REPOSITORY "/releases");
#endif
text(L"InstallLocation",root);text(L"InstallDate",date);text(L"DisplayIcon",root+L"\\"+target(install_plan::shortcuts()[0]));
 text(L"UninstallString",L"\""+uninstaller+L"\"");text(L"QuietUninstallString",L"\""+uninstaller+L"\" /quiet");number(L"EstimatedSize",DWORD(bytes/1024));number(L"NoModify",1);number(L"NoRepair",1);
 return ok;
}
static bool registration(const std::wstring& uninstaller,unsigned long long bytes){
 HKEY key{};
 if(RegCreateKeyExW(registryRoot(),registryKey().c_str(),0,nullptr,0,KEY_SET_VALUE|view(),nullptr,&key,nullptr)!=ERROR_SUCCESS)return false;
 const bool ok=writeRegistration(key,uninstaller,bytes);
 RegCloseKey(key);
 return ok;
}
static bool integrate(bool shortcuts,bool onDesktop,decltype(&registration) registerFixmere=registration,
                      decltype(&link) saveLink=link){
 if(!canRegisterHere()){retryIntegration=false;return false;}
 const auto uninstaller=root+L"\\"+install_plan::uninstaller;
 const bool registered=registerFixmere(uninstaller,installedBytes);
 bool links=true;
 if(shortcuts){
  const auto menu=startMenu();
  if(menu.empty()||!Directory(menu))links=false;
  else{
   for(const auto& sc:install_plan::shortcuts()){
    const bool saved=saveLink(menu+L"\\"+sc.title+L".lnk",root+L"\\"+target(sc),sc.title);
    links&=saved;
    if(saved&&sc.previousTitle&&!DeleteFileW((menu+L"\\"+sc.previousTitle+L".lnk").c_str())){const DWORD e=GetLastError();if(e!=ERROR_FILE_NOT_FOUND&&e!=ERROR_PATH_NOT_FOUND)links=false;}
   }
   if(links)for(auto old:install_plan::retiredShortcuts)DeleteFileW((menu+L"\\"+old+L".lnk").c_str());
   links&=saveLink(menu+L"\\Uninstall Fixmere.lnk",uninstaller,L"Remove Fixmere from this computer");
  }
 }
 if(onDesktop){
  const auto desk=desktop();
  links&=!desk.empty()&&Directory(desk)&&saveLink(desk+L"\\Fixmere.lnk",root+L"\\"+target(install_plan::shortcuts()[0]),L"Fixmere");
 }
 retryIntegration=!registered||!links;
 if(retryIntegration){
  note=L"Fixmere installed. ";
  if(!registered&&!links)note+=L"Apps & features and shortcuts are incomplete.";
  else if(!registered)note+=L"The Apps & features entry is incomplete.";
  else note+=L"Some requested shortcuts could not be created.";
 }else note=cleanupWarning.empty()?L"Fixmere is installed in "+root+L".":cleanupWarning;
 return !retryIntegration;
}
static bool stageMetadata(const std::wstring& stage,const State& state,const std::vector<std::wstring>& files){
 if(!Remember(state))return false;
 HRSRC resource=FindResourceW(nullptr,MAKEINTRESOURCEW(300),RT_RCDATA);
 const DWORD length=resource?SizeofResource(nullptr,resource):0;
 const auto data=resource?static_cast<const char*>(LockResource(LoadResource(nullptr,resource))):nullptr;
 if(!length||!data||!atomic_text_save::save_bytes(stage+L"\\"+install_plan::uninstaller,{data,length}))return false;
 const std::wstring ini=std::wstring(L"[Fixmere]\r\nDistribution=setup\r\nVersion=")+FIXMERE_VERSION_TEXT+L"\r\nPayload="+payloadIdentity+
                        L"\r\nArchitecture="+(native==1?L"x86":L"x64")+L"\r\n";
 return atomic_text_save::save(stage+L"\\"+install_plan::marker,ini)&&
        install_plan::writeList(stage+L"\\"+install_plan::fileList,files);
}
static bool stillInstalled(){
 const auto manifest=root+L"\\"+install_plan::marker;
 if(install_plan::entry(manifest)!=install_plan::Entry::File||
    install_plan::entry(root+L"\\"+install_plan::fileList)!=install_plan::Entry::File||
    install_plan::entry(install_plan::workPath(root)+L"\\moves")!=install_plan::Entry::Missing)return false;
 wchar_t actual[128]{};
 GetPrivateProfileStringW(L"Fixmere",L"Payload",L"",actual,128,manifest.c_str());
 return wcscmp(actual,payloadIdentity)==0;
}
// The version in the install folder when it is later than this Setup's; empty otherwise.
static std::wstring newerInstalled(){
 wchar_t text[32]{};
 GetPrivateProfileStringW(L"Fixmere",L"Version",L"",text,_countof(text),(root+L"\\"+install_plan::marker).c_str());
 std::string version;
 for(const wchar_t* c=text;*c;++c)version+=char(*c<128?*c:'?');
 return home_updates::compare(version,FIXMERE_VERSION_ASCII).value_or(0)>0?text:L"";
}
static void beginFinishing(){
 finishing=true;
 if(win&&phase==1){
  EnableWindow(secondary,FALSE);
  Announce(0,L"Finishing Setup. Keep this window open.");
 }
 Text(L"Finishing Setup...");
}
static bool Install(bool shortcuts,bool onDesktop){
 retryIntegration=recovered=wrongFolder=false;
 cleanupWarning.clear();
 if(native==3){note=L"Fixmere runs on x64 and x86 Windows. This PC has an ARM processor.";return false;}
 wchar_t full[MAX_PATH]{};
 const auto length=GetFullPathNameW(root.c_str(),MAX_PATH,full,nullptr);
 if(root.size()<4||(testRoot.empty()&&root.size()>120)||root[1]!=L':'||root[2]!=L'\\'||!length||length>=MAX_PATH||root!=full){
  wrongFolder=true;note=L"Choose a folder on a local drive, with a path of at most 120 characters.";return false;
 }
 const SetupLock lock;
 if(!lock.acquired()){note=L"Close the other Fixmere Setup or uninstaller, then try again.";return false;}
 retryPreviousInstall();
 std::wstring oldRoot;
 const bool hasPrevious=registeredPrevious(oldRoot);
 const bool previousWasDefault=hasPrevious&&checked_tools::equal(oldRoot,previousDefault());
 if(previousWasDefault&&checked_tools::equal(root,oldRoot))root=defaultRoot();
 const bool replacing=hasPrevious&&(checked_tools::equal(root,oldRoot)||
                                    (previousWasDefault&&checked_tools::equal(root,defaultRoot())));
 const bool inPlace=replacing&&checked_tools::equal(root,oldRoot)&&
                    install_plan::entry(root+L"\\"+previousFileList)==install_plan::Entry::File;
 if(!canRegisterHere())return false;
 // Keep the old installation reachable while the new payload, registration and links are committed.
 // A registered custom folder can be updated in place using the previous ownership list.
 const auto legacyOwnership=root+L"\\"+previousFileList;
 secure_launch::DirectoryChain held;
 bool safe=false;
 if(!holdInstall(root,held,true,safe)){wrongFolder=true;note=L"Setup could not open or create this folder. Choose another folder, or Program Files.";return false;}
 // An uninstall leaves its staged copy (.fixmere-uninstall-{GUID}.exe) for the next restart; once it has exited the copy can go now.
 // Only in a Fixmere folder or one holding nothing else: a folder Setup is about to refuse is left untouched.
 WIN32_FIND_DATAW stale{};
 if(HANDLE found=(GetFileAttributesW((root+L"\\"+install_plan::fileList).c_str())!=INVALID_FILE_ATTRIBUTES||OnlyStaged(root))?
    FindFirstFileW((root+L"\\.fixmere-uninstall-*.exe").c_str(),&stale):INVALID_HANDLE_VALUE;found!=INVALID_HANDLE_VALUE){
  do if(StagedUninstaller(stale.cFileName)&&!(stale.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))
   DeleteFileW((root+L"\\"+stale.cFileName).c_str());
  while(FindNextFileW(found,&stale));
  FindClose(found);
 }
 if(!inPlace&&!EmptyOrFixmere(root,install_plan::fileList)&&install_plan::entry(install_plan::workPath(root))!=install_plan::Entry::Directory){
  wrongFolder=true;note=L"The install folder already holds other files. Choose a new or empty folder, or Program Files.";return false;
 }
 if(inPlace&&(!safe||install_plan::entry(root+L"\\.waymark-setup")!=install_plan::Entry::Missing)){
  note=L"Finish the previous Setup or restore its folder permissions, then try again.";return false;
 }
 if(!safe&&testRoot.empty()&&!UnderProgramFiles(root)&&!takeFolder(root,held))return false;
 if(install_plan::entry(install_plan::workPath(root)+L"\\moves")==install_plan::Entry::File)beginFinishing();
 switch(install_plan::recover(root)){
 case install_plan::Recovery::Restored:
  recovered=true;note=L"Setup restored the previous installation. Close any Fixmere tools, then retry.";
  return false;
 case install_plan::Recovery::Blocked:
  note=L"Setup's .fixmere-setup folder is blocked. Close Fixmere tools or resolve the folder conflict, then retry.";
  return false;
 case install_plan::Recovery::Ready:break;
 }
 const auto ownership=root+L"\\"+install_plan::fileList;
 std::vector<std::wstring> previous;
 const auto oldOwnership=inPlace&&install_plan::entry(ownership)==install_plan::Entry::Missing?legacyOwnership:ownership;
 if(install_plan::entry(oldOwnership)!=install_plan::Entry::Missing&&
    (!install_plan::readList(oldOwnership,previous,true)||previous.empty())){
  note=L"Setup could not read the previous installation's file list. Check access to fixmere-files.txt and retry.";return false;
 }
 if(oldOwnership==legacyOwnership)previous.push_back(previousFileList);
 if(!install_plan::begin(root)){note=L"Setup could not create its staging folder. Check disk space and permissions, then retry.";return false;}
 const auto stage=install_plan::workPath(root)+L"\\stage";
 mask=(1u<<(sizeof(payloadCabs)/sizeof(payloadCabs[0])))-1;setupFilter=true;
 installedBytes=0;
 std::vector<std::wstring> files;
 for(const auto& file:payloadFiles)if(Selected(file)){files.push_back(file.name);installedBytes+=file.size;}
 for(auto name:{install_plan::uninstaller,L".fixmere-verified",install_plan::marker,install_plan::fileList})files.push_back(name);
 const auto retired=install_plan::retiredFiles(previous,files);
 auto tracked=files;
 tracked.insert(tracked.end(),retired.begin(),retired.end()); // ownership survives interruptions during retired-file removal
 State state{stage};
 if(!Inspect(state)||!Extract(state)||!stageMetadata(stage,state,tracked)||!Pump()){
  install_plan::discard(root);
  note=canceled?L"Setup was cancelled. The installed files were kept.":L"Setup could not stage or verify its files. Check disk space and permissions, then retry.";
  return false;
 }
 beginFinishing();
 std::wstring failed;
 if(!install_plan::commit(root,files,previous,failed,[]{Pump();})){
  const auto result=install_plan::recover(root);
  if(result==install_plan::Recovery::Blocked)
   note=L"Recovery is blocked. Close Fixmere tools and retry in this folder.";
  else
   note=L"Installed files were kept. Close Fixmere tools or check the file below, then retry.";
  bootui::job.detail=failed;
  return false;
 }
 if(!install_plan::discard(root))cleanupWarning=L"Fixmere installed. Setup's temporary files remain. Close Fixmere tools and rerun Setup to clean up.";
 if(!inPlace&&!retired.empty()){
  std::vector<std::wstring> remaining;
  install_plan::removeInstalled(root,retired,&remaining);
  files.insert(files.end(),remaining.begin(),remaining.end());
  const bool saved=install_plan::writeList(ownership,files);
  if(!remaining.empty())cleanupWarning=L"Fixmere installed. Some old files remain listed for removal. Close Fixmere tools and rerun Setup.";
  else if(!saved)cleanupWarning=L"Fixmere installed. Setup could not refresh the file list. Rerun Setup to retry.";
 }
 if(!fixtureMayWrite()){
  for(const auto& entry:payloadFiles){
   if(!Selected(entry))continue;
   secure_launch::Pin file;
   if(!file.open(root+L"\\"+entry.name)||!MatchesManifest(file.file.value,entry)){
    note=L"Setup could not verify the installed files. Run Setup again before opening Fixmere.";return false;
   }
  }
 }
 if(!integrate(shortcuts,onDesktop))return false;
 if(inPlace){
  std::vector<std::wstring> remaining;
  install_plan::removeInstalled(root,retired,&remaining);
  files.insert(files.end(),remaining.begin(),remaining.end());
  if(!install_plan::writeList(ownership,files)||!remaining.empty())
   cleanupWarning=L"Fixmere installed. Some files from the previous installation are still listed for removal.";
 }
 finishPreviousIntegration(replacing);
 return true;
}
// Programs that Fixmere Startup starts a few minutes after sign-in. Each has a task in this folder.
static size_t delayedStarts(){
 if(!testRoot.empty())return 0;
 wchar_t windows[MAX_PATH]{};const UINT n=GetSystemWindowsDirectoryW(windows,MAX_PATH);if(!n||n>=MAX_PATH)return 0;
 WIN32_FIND_DATAW d{};size_t count=0;
 const HANDLE f=FindFirstFileW((std::wstring(windows)+(native==2&&sizeof(void*)==4?L"\\Sysnative":L"\\System32")+L"\\Tasks\\Fixmere\\Delayed start\\*").c_str(),&d);if(f==INVALID_HANDLE_VALUE)return 0;
 do if(!(d.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))++count;while(FindNextFileW(f,&d));FindClose(f);return count;}
// The installed Startup tool puts them back, with the same checks as its own window.
static void restoreDelays(){
 const auto tool=root+(native==1?L"\\Apps\\Legacy\\X86\\FixmereStartup.exe":L"\\Apps\\Legacy\\X64\\FixmereStartup.exe");std::wstring line=L"\""+tool+L"\" --restore-delays";
 STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION info{};if(!CreateProcessW(tool.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&startup,&info))return;
 const secure_launch::Handle process(info.hProcess),thread(info.hThread);
 if(WaitForSingleObject(process.value,60000)!=WAIT_OBJECT_0){TerminateProcess(process.value,1);WaitForSingleObject(process.value,5000);}}
static bool Uninstall(bool settings,bool delays){
 const SetupLock lock;
 if(!lock.acquired()){note=L"Close the other Fixmere Setup or uninstaller, then try again.";return false;}
 secure_launch::DirectoryChain held;bool safe=false;
 if(!holdInstall(root,held,false,safe)){note=L"Setup could not open the Fixmere folder. Close Fixmere tools and try again.";return false;}
 if(install_plan::recover(root)==install_plan::Recovery::Blocked){note=L"Setup's recovery is blocked. Close Fixmere tools and run Setup again before uninstalling.";return false;}
 std::vector<std::wstring> files;
 if(!install_plan::readUninstallList(root,files)){
  note=L"Fixmere's file list is missing or damaged. Run Setup in this folder before uninstalling.";return false;
 }
 const auto owner=registrationOwner();
 const bool sharedIntegration=owner==RegistrationOwner::Here||owner==RegistrationOwner::Missing;
 if(sharedIntegration&&!retryPreviousInstall()){
  note=L"Close tools from the previous installation, then run Uninstall Fixmere again.";
  return false;
 }
 if(delays&&sharedIntegration&&delayedStarts())restoreDelays();
 const auto original=root+L"\\"+install_plan::uninstaller;
 const auto& staged=stagedWorker;
 if(!staged.empty()){
  // The supervisor waits for the worker. Move their shared image out of the removal list.
  if(install_plan::entry(original)!=install_plan::Entry::File||
     std::none_of(files.begin(),files.end(),[](const std::wstring& file){return !_wcsicmp(file.c_str(),install_plan::uninstaller);})){
   note=L"The uninstaller is missing from Fixmere's installed files. Run Setup before uninstalling.";return false;
  }
  if(!MoveFileExW(original.c_str(),staged.c_str(),MOVEFILE_WRITE_THROUGH)){
   note=L"Windows could not move the running uninstaller. Close other Fixmere windows and retry.";return false;
  }
 }
 const size_t failed=install_plan::removeInstalled(root,files);
 if(failed){
  note=std::to_wstring(failed)+L" files could not be removed. Close the Fixmere tools and run the uninstaller again.";
  if(!staged.empty()&&!MoveFileExW(staged.c_str(),original.c_str(),MOVEFILE_WRITE_THROUGH))
   note=L"Removal stopped and Windows could not restore the uninstaller's name. Run Setup to restore it. The moved copy is at "+staged+L".";
  return false;
 }
 workerCleanupReady=!staged.empty();
 const auto menu=startMenu(), desk=desktop();
 // A shortcut or entry that is already gone is fine; any other failure is reported, so the result never claims a clean
 // uninstall while Start or Apps & features still point at deleted files.
 size_t left=0;const auto gone=[&](const std::wstring& lnk){if(!DeleteFileW(lnk.c_str())){const DWORD e=GetLastError();if(e!=ERROR_FILE_NOT_FOUND&&e!=ERROR_PATH_NOT_FOUND)++left;}};
 if(sharedIntegration&&!menu.empty()){
  for(const auto& sc:install_plan::shortcuts()){
   gone(menu+L"\\"+sc.title+L".lnk");
   if(sc.previousTitle)gone(menu+L"\\"+sc.previousTitle+L".lnk");
  }
  for(auto old:install_plan::retiredShortcuts)gone(menu+L"\\"+old+L".lnk");
  gone(menu+L"\\Uninstall Fixmere.lnk");RemoveDirectoryW(menu.c_str());
 }
 if(sharedIntegration&&!desk.empty())gone(desk+L"\\Fixmere.lnk");
 const LSTATUS entry=owner==RegistrationOwner::Here?RegDeleteKeyExW(registryRoot(),registryKey().c_str(),view(),0):ERROR_SUCCESS;const bool settingsLeft=settings&&testRoot.empty()&&!fixmere_local::removeSettings();
 RemoveDirectoryW(root.c_str());
 if(entry!=ERROR_SUCCESS&&entry!=ERROR_FILE_NOT_FOUND){note=L"Fixmere's files were removed, but Windows kept its entry in Apps & features (error "+std::to_wstring(entry)+L"). Install Fixmere again with Setup, then uninstall it to clear the entry.";return false;}
 if(owner==RegistrationOwner::Unknown){note=L"Fixmere's files were removed. The Apps & features entry and shortcuts could not be checked.";return false;}
 if(left){note=L"Fixmere's files were removed, but "+std::to_wstring(left)+(left==1?L" shortcut":L" shortcuts")+L" could not be deleted. Delete them from the Start menu or desktop.";return false;}

 const auto waiting=sharedIntegration?delayedStarts():0;
 if(waiting&&!settingsLeft){note=L"Fixmere has been removed. "+std::to_wstring(waiting)+(waiting==1?L" program still starts":L" programs still start")+L" a few minutes after sign-in (Task Scheduler, folder Fixmere).";return true;}
 if(settingsLeft){note=L"Fixmere has been removed, but some of its settings could not be deleted (%LOCALAPPDATA%\\Fixmere\\settings.ini, the drive health history or HKCU\\Software\\Fixmere). Your images, reports and activity logs were kept.";return true;}
 note=L"Fixmere has been removed. Your images, reports and activity logs were kept.";return true;}
// ---------- window ----------
static int delayRow=0; /* extra height for delaysBox when there are delayed starts */
static void Layout(){auto show=[](HWND c,bool v){ShowWindow(c,v?SW_SHOWNA:SW_HIDE);};const bool choose=phase==0,working=phase==1,retry=phase==2&&(retryIntegration||recovered);ui::clearCards(win);
 ui::place(ui::brandControl,24,20,40,40);ui::place(titleText,80,18,440,32);ui::place(subText,80,52,440,22);ui::place(banner,24,90,512,54);
 for(HWND c:{pathLabel,pathBox,changeButton,startBox,desktopBox,openBox})show(c,choose&&!removing);show(settingsBox,choose&&removing);show(delaysBox,choose&&removing&&delayRow);show(retainedText,choose&&removing);show(listText,removing&&choose);show(bootui::view,!choose);
 if(choose&&!removing){ui::card(win,24,156,512,80);ui::place(pathLabel,40,166,200,22);ui::place(pathBox,40,192,392,32);ui::place(changeButton,440,192,80,32);ui::card(win,24,248,512,116);ui::place(startBox,40,258,480,30);ui::place(desktopBox,40,292,480,30);ui::place(openBox,40,326,480,30);}
 if(choose&&removing){ui::card(win,24,156,512,92);ui::place(listText,40,166,480,74);ui::card(win,24,260,512,70+delayRow);if(delayRow)ui::place(delaysBox,40,270,480,30);ui::place(settingsBox,40,270+delayRow,480,30);ui::place(retainedText,40,300+delayRow,480,24);}
 if(!choose){ui::card(win,24,156,512,100);ui::place(bootui::view,40,168,480,progress_card::height(bootui::job,480));}
 SetWindowTextW(primary,choose?(removing?L"Uninstall":L"Install"):working?L"":retry?L"Try again":L"Close");if(removing&&choose)SetPropW(primary,L"FixmereDanger",(HANDLE)1);else RemovePropW(primary,L"FixmereDanger");show(primary,!working);
 SetWindowTextW(secondary,retry?L"Close":L"Cancel");EnableWindow(secondary,!working||!finishing);show(secondary,phase!=2||retry);
 const int pw=std::max(110,ui::fitButton(primary)); // one action row, workflow order: Cancel, then the main action last (each alone when the other is hidden)
 const int cw=std::max(110,ui::fitButton(secondary));const int rowY=choose?(removing?350+delayRow:388):280;
 ui::place(secondary,24,rowY,cw,38);ui::place(primary,phase==2&&!retry?24:24+cw+12,rowY,pw,38);
 RECT outer{},inner{};GetWindowRect(win,&outer);GetClientRect(win,&inner);const int height=int(outer.bottom-outer.top)-int(inner.bottom)+ui::d(rowY+56);if(height!=int(outer.bottom-outer.top))SetWindowPos(win,nullptr,0,0,int(outer.right-outer.left),height,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
 ui::laidOut(win);} // children too: the buttons that were hidden or moved repaint with the page
static void Announce(int level,const std::wstring&text){tone=level;note=text;SetWindowTextW(banner,note.c_str());InvalidateRect(banner,nullptr,FALSE);}
static void Browse(){IFileOpenDialog*d=nullptr;if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&d))))return;DWORD o=0;d->GetOptions(&o);d->SetOptions(o|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM);d->SetTitle(L"Choose where to install Fixmere");
 if(SUCCEEDED(d->Show(win))){IShellItem*item=nullptr;if(SUCCEEDED(d->GetResult(&item))){PWSTR p=nullptr;if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&p))){SetWindowTextW(pathBox,InstallFolder(p).c_str());CoTaskMemFree(p);}item->Release();}}d->Release();}
// The card after the work ends: full and green when it worked, red and where it stopped when it did not.
static void Settle(bool ok){
 auto& job=bootui::job;
 if(ok){job.permille=1000;job.showPercent=!removing;} // a removal counts no steps: a full bar without a percentage
 job.tone=(retryIntegration||!cleanupWarning.empty()||recovered)?progress_card::Warn:ok?progress_card::Good:progress_card::Bad;
 job.title=retryIntegration?L"Fixmere installed":recovered?L"Previous installation restored":ok?L"Done":L"Stopped";
 if(ok)job.detail=removing?L"Only the files Setup installed were removed.":root;
 else if(retryIntegration)job.detail=cleanupWarning.empty()?L"Choose Try again to complete Setup.":L"Some old files or temporary files still need cleanup.";
 bootui::refresh(true);
}
// Fixmere tools still running from the install folder would block removal: list them and offer to close them first.
struct RunningTool {
 secure_launch::Handle process;
 DWORD pid;
 std::wstring name;
};
static std::vector<RunningTool> RunningTools(){
 std::vector<RunningTool> found;
 const auto prefix=root+L"\\";
 const auto uninstaller=prefix+install_plan::uninstaller; // The waiting supervisor uses the same image.
 secure_launch::Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
 if(!snapshot)return found;
 PROCESSENTRY32W entry{sizeof(entry)};
 for(BOOL ok=Process32FirstW(snapshot.value,&entry);ok;ok=Process32NextW(snapshot.value,&entry)){
  if(entry.th32ProcessID==GetCurrentProcessId())continue;
  secure_launch::Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE|SYNCHRONIZE,
                                            FALSE,entry.th32ProcessID));
  if(!process)continue;
  wchar_t image[32768];DWORD size=_countof(image);
  if(QueryFullProcessImageNameW(process.value,0,image,&size)&&size>prefix.size()&&
     CompareStringOrdinal(image,int(prefix.size()),prefix.c_str(),int(prefix.size()),TRUE)==CSTR_EQUAL&&
     CompareStringOrdinal(image,int(size),uninstaller.c_str(),-1,TRUE)!=CSTR_EQUAL)
   found.push_back({std::move(process),entry.th32ProcessID,entry.szExeFile});
 }
 return found;
}
static BOOL CALLBACK CloseToolWindow(HWND window,LPARAM list){
 DWORD pid=0;GetWindowThreadProcessId(window,&pid);
 for(const auto& tool:*reinterpret_cast<std::vector<RunningTool>*>(list))
  if(tool.pid==pid&&WaitForSingleObject(tool.process.value,0)==WAIT_TIMEOUT&&
     IsWindowVisible(window)&&!GetWindow(window,GW_OWNER))PostMessageW(window,WM_CLOSE,0,0);
 return TRUE;
}
static void ForceClose(HANDLE verified,decltype(&WaitForSingleObject) wait=WaitForSingleObject,
                       decltype(&TerminateProcess) terminate=TerminateProcess){
 if(wait(verified,0)==WAIT_TIMEOUT&&terminate(verified,1))wait(verified,5000);
}
static bool CloseRunningTools(){
 auto tools=RunningTools();if(tools.empty())return true;
 std::wstring names;for(const auto& tool:tools)names+=L"\n  "+tool.name;
 if(!bootui::confirm(L"Close the open Fixmere tools?",(L"These Fixmere tools are still running and would stop the uninstall:"+names+L"\n\nFixmere asks each one to close, as if you closed it yourself.").c_str(),L"Close them and continue"))return false;
 EnumWindows(CloseToolWindow,LPARAM(&tools));
 for(int i=0;i<40;++i){
  const auto stillRunning=std::any_of(tools.begin(),tools.end(),[](const RunningTool& tool){
   return WaitForSingleObject(tool.process.value,0)==WAIT_TIMEOUT;
  });
  if(!stillRunning)return RunningTools().empty();
  Sleep(200);
 }
 tools.erase(std::remove_if(tools.begin(),tools.end(),[](const RunningTool& tool){
  return WaitForSingleObject(tool.process.value,0)!=WAIT_TIMEOUT;
 }),tools.end());
 if(tools.empty())return RunningTools().empty();
 names.clear();for(const auto& tool:tools)names+=L"\n  "+tool.name;
 if(!bootui::confirm(L"Some Fixmere tools did not close",(L"Still running:"+names+L"\n\nForce them to close? Unsaved work in them is lost.").c_str(),L"Force close"))return false;
 for(const auto& tool:tools)ForceClose(tool.process.value);
 return RunningTools().empty();
}
static void Go(){wchar_t path[MAX_PATH*2]{};GetWindowTextW(pathBox,path,MAX_PATH*2);if(!removing)root=CleanFolder(path);const bool shortcuts=checked(startBox),onDesktop=checked(desktopBox),open=checked(openBox),settings=checked(settingsBox),delays=checked(delaysBox);
 if(removing&&!retryIntegration&&!CloseRunningTools())return;
 if(!removing&&!retryIntegration)if(const auto newer=newerInstalled();!newer.empty()&&
   ui::ask(win,L"Fixmere Setup",(L"Replace Fixmere "+newer+L" with an older version?").c_str(),
    L"This Setup installs version " FIXMERE_VERSION_TEXT L". Your reports and settings are kept, but newer tools and fixes are removed.",L"",
    {IDYES,L"Install the older version"},L"Cancel")!=IDYES)return;
 canceled=false;finishing=false;bootui::closeRequested=false;bootui::job=progress_card::Card();bootui::job.permille=removing?-1:0;bootui::job.title=removing?L"Removing Fixmere":L"Installing Fixmere";bootui::job.detail=root;bootui::refresh(true); // removal reports no steps, so no percentage
 phase=1;Layout();Announce(0,removing?L"Removing Fixmere from "+root:L"Installing to "+root);
 if(retryIntegration){
  const SetupLock lock;
  if(!lock.acquired()){note=L"Close the other Fixmere Setup or uninstaller, then try again.";succeeded=false;}
  else if(!stillInstalled()){
   note=L"The installation changed. Close this window and run Setup again.";
   retryIntegration=succeeded=false;
   cleanupWarning.clear();
  }else{
   beginFinishing();
   succeeded=integrate(shortcuts,onDesktop);
   if(succeeded)finishPreviousIntegration(true);
  }
 }else succeeded=removing?Uninstall(settings,delays):Install(shortcuts,onDesktop);
 finishing=false;
 if(!succeeded&&!removing&&!retryIntegration&&!recovered&&wrongFolder){
  phase=0;Announce(2,note);Layout();SetFocus(pathBox);SendMessageW(pathBox,EM_SETSEL,0,-1);return;}
 phase=2;Settle(succeeded);
 Announce((retryIntegration||!cleanupWarning.empty()||recovered)?2:succeeded?1:3,note);Layout();SetFocus(primary);
 if(succeeded&&!removing&&open)ShellExecuteW(nullptr,nullptr,(root+L"\\"+target(install_plan::shortcuts()[0])).c_str(),nullptr,root.c_str(),SW_SHOWNORMAL);}
static LRESULT CALLBACK Window(HWND w,UINT m,WPARAM a,LPARAM b){if(LRESULT painted=0;ui::paintSurface(w,m,painted))return painted;switch(m){
 case WM_CTLCOLORSTATIC:return ui::color(reinterpret_cast<HDC>(a),reinterpret_cast<HWND>(b));
 case WM_DRAWITEM:{auto p=reinterpret_cast<DRAWITEMSTRUCT*>(b);if(p->CtlID==20){ui::buffered(p,[](DRAWITEMSTRUCT*d){
  ui::banner(d->hDC,d->rcItem,tone,L"",ui::ground);
  RECT area=d->rcItem;
  area.left+=ui::d(50);area.right-=ui::d(12);
  const auto old=SelectObject(d->hDC,ui::strong);
  SetTextColor(d->hDC,ui::ink);SetBkMode(d->hDC,TRANSPARENT);
  RECT measured=area;
  const UINT flags=DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL;
  DrawTextW(d->hDC,note.c_str(),-1,&measured,flags|DT_CALCRECT);
  area.top+=std::max<LONG>(0,(area.bottom-measured.bottom)/2);
  DrawTextW(d->hDC,note.c_str(),-1,&area,flags);
  SelectObject(d->hDC,old);
 });return TRUE;}if(bootui::paintJob(p)||ui::drawButton(b))return TRUE;break;}
 case WM_NOTIFY:{LRESULT drawn=0;if(ui::customDraw(b,drawn))return drawn;break;}
 case WM_DPICHANGED:ui::changeDpi(w,a,b);Layout();return 0;
 case WM_SETTINGCHANGE:if(!ui::settingsChanged(a,b))return 0;[[fallthrough]];case WM_THEMECHANGED:case WM_SYSCOLORCHANGE:if(primary&&secondary){ui::changeDpi(w,MAKELONG(ui::dpi,ui::dpi),0);Layout();}return 0; // High Contrast and theme changes while open
 case WM_COMMAND:if(HIWORD(a)!=BN_CLICKED)return 0;if(LOWORD(a)==31&&phase==0)Browse();else if(LOWORD(a)==40){if(phase==0||(phase==2&&(retryIntegration||recovered)))Go();else if(phase==2)DestroyWindow(w);}else if(LOWORD(a)==41||LOWORD(a)==IDCANCEL)SendMessageW(w,WM_CLOSE,0,0);return 0;
 case WM_QUERYENDSESSION:return ui::endSession(w,phase==1,L"Fixmere Setup is still changing the installed files.");
 case WM_CLOSE:if(phase==1){if(!finishing)canceled=true;return 0;}DestroyWindow(w);return 0;
 case WM_DESTROY:win=nullptr;PostQuitMessage(0);return 0;}return DefWindowProcW(w,m,a,b);}
// Window title "Fixmere - Setup" / "Fixmere - Uninstall"; header "Install Fixmere" / "Uninstall Fixmere". The window is created hidden.
static bool Build(){ui::awareness();INITCOMMONCONTROLSEX c{sizeof(c),ICC_STANDARD_CLASSES};InitCommonControlsEx(&c);WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=Window;wc.lpszClassName=L"FixmereSetup";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);RegisterClassW(&wc);
 win=CreateWindowW(wc.lpszClassName,removing?L"Fixmere - Uninstall":L"Fixmere - Setup",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,100,100,nullptr,nullptr,wc.hInstance,nullptr);if(!win)return false;
 ui::init(win);ui::surface(win);const auto delayed=removing?delayedStarts():0;delayRow=delayed?34:0;bootui::sizeClient(win,560,removing?380:432);
 titleText=ui::text(win,removing?L"Uninstall Fixmere":L"Install Fixmere",1,ui::title);ULONGLONG bytes=0;for(const auto&f:payloadFiles)if((!f.arch||f.arch==native)&&!install_plan::retiredVendorPath(f.name))bytes+=f.size;
 subText=ui::text(win,removing?root.c_str():(std::wstring(L"Version ")+FIXMERE_VERSION_TEXT+L"   ·   "+(native==1?L"x86":L"x64")+L"   ·   "+std::to_wstring(bytes/1000000)+L" MB   ·   "+FIXMERE_PUBLISHER_TEXT).c_str(),2,nullptr,SS_PATHELLIPSIS);ui::secondary(subText);for(auto t:{titleText,subText})SetPropW(t,L"FixmereCanvas",(HANDLE)1);
 banner=CreateWindowW(L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_OWNERDRAW,0,0,1,1,win,(HMENU)20,nullptr,nullptr);
 pathLabel=ui::text(win,L"Install to",3,ui::strong);pathBox=CreateWindowExW(0,L"EDIT",root.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,0,0,1,1,win,(HMENU)30,nullptr,nullptr);SendMessageW(pathBox,WM_SETFONT,(WPARAM)ui::body,FALSE);ui::field(pathBox);changeButton=ui::button(win,L"Change...",31);
 auto box=[&](const wchar_t*label,int id,bool on){HWND c=CreateWindowW(L"BUTTON",label,WS_CHILD|WS_TABSTOP|BS_AUTOCHECKBOX,0,0,1,1,win,(HMENU)(INT_PTR)id,nullptr,nullptr);SendMessageW(c,WM_SETFONT,(WPARAM)ui::body,FALSE);SendMessageW(c,BM_SETCHECK,on?BST_CHECKED:BST_UNCHECKED,0);ui::toggle(c);return c;};
 startBox=box(L"Create Start menu shortcuts for five tools and the uninstaller",32,true);desktopBox=box(L"Desktop shortcut",33,false);openBox=box(L"Open Fixmere when setup finishes",34,true);settingsBox=box(L"Also forget Fixmere settings and saved folder locations",35,false);
 delaysBox=box((L"Start "+std::to_wstring(delayed)+(delayed==1?L" delayed program":L" delayed programs")+L" together with Windows again").c_str(),38,true);
 retainedText=ui::text(win,L"Findings, repair history and downloaded driver packs are kept.",37);ui::secondary(retainedText);
 listText=ui::text(win,(L"These are removed:\r\n✓  Program files in "+root+L"\r\n✓  Start menu and desktop shortcuts\r\n✓  Apps & features entry").c_str(),36);
 bootui::job=progress_card::Card();bootui::job.permille=0;bootui::view=CreateWindowExW(0,L"STATIC",L"Setup progress",WS_CHILD|SS_OWNERDRAW,0,0,1,1,win,(HMENU)(INT_PTR)bootui::viewId,nullptr,nullptr);
 primary=ui::button(win,L"Install",40,true);secondary=ui::button(win,L"Cancel",41);
 if(removing)Announce(1,L"Your images, reports and activity logs are kept");else Announce(0,L"Choose where to install Fixmere and which shortcuts to create.");
 Layout();return true;}
static int installExit(){return succeeded?0:retryIntegration?4:recovered?5:3;}
static int Show(){if(!Build())return 2;ShowWindow(win,SW_SHOWNORMAL);MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){if(!IsDialogMessageW(win,&msg)){TranslateMessage(&msg);DispatchMessageW(&msg);}}ui::cleanup();return installExit();}
static constexpr DWORD uninstallCleanupReady=0x100;
static int CollectUninstallWorker(HANDLE worker,const std::wstring& staged,
                                  decltype(&WaitForSingleObject) wait=WaitForSingleObject,
                                  decltype(&GetExitCodeProcess) exitCode=GetExitCodeProcess,
                                  decltype(&DeleteFileW) removeFile=DeleteFileW,
                                  decltype(&MoveFileExW) moveFile=MoveFileExW){
 DWORD result=2;
 if(wait(worker,INFINITE)!=WAIT_OBJECT_0||!exitCode(worker,&result))return 2;
 if(result!=uninstallCleanupReady&&result!=(uninstallCleanupReady|3))return int(result);
 result&=~uninstallCleanupReady;
 if(!removeFile(staged.c_str())){
  const DWORD error=GetLastError();
  // The staged file is this process's own image, so Windows removes it, then the emptied folder, at the next restart.
  if(error!=ERROR_FILE_NOT_FOUND&&error!=ERROR_PATH_NOT_FOUND){
   if(!testRoot.empty())return int(result); /* a test install cannot queue a restart delete; the copy stays in the test folder */
   if(!moveFile(staged.c_str(),nullptr,MOVEFILE_DELAY_UNTIL_REBOOT))return 3;
   if(!root.empty())moveFile(root.c_str(),nullptr,MOVEFILE_DELAY_UNTIL_REBOOT);
   return int(result);
  }
 }
 if(!root.empty())RemoveDirectoryW(root.c_str());
 return int(result);
}
#ifndef FAST_UNINSTALL
static bool quietHomeRequested(bool launchHome,const std::wstring& requestedRoot,
                               bool previous,const std::wstring& oldRoot){
 // The 0.9.9.5 updater passes --quiet --root with its registered install path, then tries to start WaymarkHome.exe.
 return launchHome||(previous&&!requestedRoot.empty()&&checked_tools::equal(requestedRoot,oldRoot));
}
#endif
static int Main(){const auto architecture=DetectArchitecture(GetProcAddress,GetModuleHandleW);native=architecture==SuiteArchitecture::X86?1:architecture==SuiteArchitecture::X64?2:architecture==SuiteArchitecture::Arm64?3:0;
 int count=0;auto args=CommandLineToArgvW(GetCommandLineW(),&count);std::wstring stageId;
#ifndef FAST_UNINSTALL
 bool launchHome=false;
#endif
 for(int i=1;args&&i<count;++i){
  std::wstring a=args[i];
  if(a==L"--quiet"||a==L"/quiet"||a==L"/S")quiet=true;
  else if(a==L"--test-root"&&i+1<count)testRoot=args[++i];
  else if(a==L"--stage2"&&i+1<count)stageId=args[++i];
  else if(a==L"--root"&&i+1<count)root=args[++i];
#ifndef FAST_UNINSTALL
  else if(a==L"--launch-home")launchHome=true;
#endif
 }
 if(args)LocalFree(args);CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
#ifdef FAST_UNINSTALL
 removing=true;wchar_t self[32768]{};const auto selfLength=GetModuleFileNameW(nullptr,self,_countof(self));
 if(!selfLength||selfLength>=_countof(self))return 2;
 root=Parent(self);
 const auto original=root+L"\\"+install_plan::uninstaller;
 if(root.empty()||CompareStringOrdinal(self,-1,original.c_str(),-1,TRUE)!=CSTR_EQUAL)return 2;
 if(!testRoot.empty()&&CompareStringOrdinal(CleanFolder(testRoot).c_str(),-1,root.c_str(),-1,TRUE)!=CSTR_EQUAL)return 2;
 const auto stagePath=[](const std::wstring& id){return root+L"\\.fixmere-uninstall-"+id+L".exe";};
 if(!stageId.empty()){
  GUID id{};
  if(stageId.size()!=38||FAILED(IIDFromString(stageId.c_str(),&id)))return 2;
  stagedWorker=stagePath(stageId);
  headless=quiet;
  const auto result=quiet?(Uninstall(false,true)?0:3):Show();
  return result|(workerCleanupReady?uninstallCleanupReady:0);
 }
 secure_launch::Handle worker;
 secure_launch::Handle thread;
 GUID id{};
 wchar_t identifier[39]{};
 if(FAILED(CoCreateGuid(&id))||!StringFromGUID2(id,identifier,_countof(identifier)))return 2;
 {
  secure_launch::Pin pinned;
  if(!pinned.open(original))return 2;
  secure_launch::DirectoryChain held;bool safe=false;
  if(!holdInstall(root,held,false,safe))return 2;
  std::wstring line=L"\""+pinned.path+L"\" --stage2 "+identifier+(quiet?L" --quiet":L"")+
                    (testRoot.empty()?L"":L" --test-root \""+testRoot+L"\"");
  STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION info{};
  if(!CreateProcessW(pinned.path.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_SUSPENDED,
                     nullptr,root.c_str(),&startup,&info))return 2;
  worker=secure_launch::Handle(info.hProcess);
  thread=secure_launch::Handle(info.hThread);
 }
 // The child may now rename its image. This process waits in both modes and owns the final cleanup.
 if(ResumeThread(thread.value)==DWORD(-1)){TerminateProcess(worker.value,2);WaitForSingleObject(worker.value,INFINITE);return 2;}
 thread.reset();
 return CollectUninstallWorker(worker.value,stagePath(identifier));
#else
 const auto requestedRoot=root;
 if(root.empty()){
  std::wstring registered;
  if(testRoot.empty()&&registeredFolder(registered)==RegistrationOwner::Here)root=registered;
  else root=defaultRoot();
 }
 if(quiet){
  // An in-app update keeps the earlier choice: Start menu shortcuts only if they are there, the desktop one only if present.
  std::wstring oldRoot;
  const bool previous=registeredPrevious(oldRoot)&&
   (checked_tools::equal(root,oldRoot)||(checked_tools::equal(root,defaultRoot())&&
                                        checked_tools::equal(oldRoot,previousDefault())));
  const bool openHome=quietHomeRequested(launchHome,requestedRoot,previous,oldRoot);
  const bool update=previous||GetFileAttributesW((root+L"\\"+install_plan::fileList).c_str())!=INVALID_FILE_ATTRIBUTES;
  const auto present=[](const std::wstring& folder,const wchar_t* name){return !folder.empty()&&GetFileAttributesW((folder+L"\\"+name).c_str())!=INVALID_FILE_ATTRIBUTES;};
  if(const auto newer=newerInstalled();!newer.empty())note=L"Fixmere "+newer+L" is already installed. Run Setup without --quiet to replace it with " FIXMERE_VERSION_TEXT L".";
  else headless=true,succeeded=Install(!update||present(startMenu(),L"Uninstall Fixmere.lnk")||
   (previous&&present(previousMenu(),L"Uninstall Waymark.lnk")),
   update&&(present(desktop(),L"Fixmere.lnk")||(previous&&present(desktop(),L"Waymark.lnk"))));
  // Install may have moved the default Waymark root. Use the verified destination.
  if(succeeded&&openHome)ShellExecuteW(nullptr,nullptr,(root+L"\\"+target(install_plan::shortcuts()[0])).c_str(),
                                      nullptr,root.c_str(),SW_SHOWNORMAL);
  if(const HANDLE err=GetStdHandle(STD_ERROR_HANDLE);err&&err!=INVALID_HANDLE_VALUE&&(!succeeded||!cleanupWarning.empty())){
   const std::wstring line=note+L"\r\n"+(retryIntegration&&!cleanupWarning.empty()?cleanupWarning+L"\r\n":L"");
   const int size=WideCharToMultiByte(CP_UTF8,0,line.data(),int(line.size()),nullptr,0,nullptr,nullptr);
   if(size>0){std::string output(size_t(size),'\0');DWORD written=0;WideCharToMultiByte(CP_UTF8,0,line.data(),int(line.size()),output.data(),size,nullptr,nullptr);WriteFile(err,output.data(),DWORD(size),&written,nullptr);}
  }
  return installExit();
 }
 return Show();
#endif
}
}
#ifndef FAST_UI_TEST
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){return setup::Main();}
#endif
