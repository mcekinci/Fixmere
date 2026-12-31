#pragma once
#include "architecture.hpp"
#include "checked_tool_launch.hpp"
#include "install_plan.hpp"
#include <shlobj.h>
#include <tlhelp32.h>

namespace legacy_install {
inline constexpr wchar_t currentRegistration[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Fixmere";
inline constexpr wchar_t previousRegistration[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Waymark";
inline constexpr wchar_t previousFileList[]=L"waymark-files.txt";
inline constexpr wchar_t pendingValue[]=L"PendingPreviousInstall";

inline std::wstring defaultRoot(bool x64,const wchar_t* name){
 PWSTR folder=nullptr;
 std::wstring path;
 if(SUCCEEDED(SHGetKnownFolderPath(x64?FOLDERID_ProgramFilesX64:FOLDERID_ProgramFiles,0,nullptr,&folder)))
  path=folder;
 CoTaskMemFree(folder);
 if(path.empty()&&x64){
  wchar_t fallback[MAX_PATH]{};
  DWORD bytes=sizeof(fallback);
  if(RegGetValueW(HKEY_LOCAL_MACHINE,L"Software\\Microsoft\\Windows\\CurrentVersion",L"ProgramFilesDir",
                 RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,nullptr,fallback,&bytes)==ERROR_SUCCESS)path=fallback;
 }
 return path.empty()?path:path+L"\\"+name;
}

struct SetupLock {
 // The previous Setup and uninstaller must also stay out of this transaction.
 HANDLE mutex=CreateMutexW(nullptr,FALSE,L"Global\\Waymark-Setup-Transaction");
 DWORD wait=mutex?WaitForSingleObject(mutex,0):WAIT_FAILED;
 bool acquired() const {return wait==WAIT_OBJECT_0||wait==WAIT_ABANDONED;}
 ~SetupLock(){if(acquired())ReleaseMutex(mutex);if(mutex)CloseHandle(mutex);}
};

inline bool processIn(const std::wstring& folder){
 secure_launch::Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
 PROCESSENTRY32W entry{sizeof(entry)};
 if(!snapshot||!Process32FirstW(snapshot.value,&entry))return true;
 const auto prefix=folder+L"\\";
 do{
  secure_launch::Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,entry.th32ProcessID));
  if(!process)continue;
  wchar_t image[32768];
  DWORD length=_countof(image);
  if(QueryFullProcessImageNameW(process.value,0,image,&length)&&length>prefix.size()&&
     CompareStringOrdinal(image,int(prefix.size()),prefix.c_str(),int(prefix.size()),TRUE)==CSTR_EQUAL)return true;
 }while(Process32NextW(snapshot.value,&entry));
 return GetLastError()!=ERROR_NO_MORE_FILES;
}

/* Check only the owned files and their parents. An unrelated directory may hold user data or a link. */
inline bool readyToRemove(const std::wstring& root,const std::wstring& relative,bool requireProtection){
 if(!install_plan::managedPath(relative)||!install_plan::safeTree(root,relative))return false;
 const auto path=root+L"\\"+relative;
 if(requireProtection){
  auto parent=path.substr(0,path.find_last_of(L'\\'));
  while(parent.size()>root.size()&&install_plan::entry(parent)==install_plan::Entry::Missing)
   parent.resize(parent.find_last_of(L'\\'));
  secure_launch::DirectoryChain parents;
  if(!parents.open(parent,READ_CONTROL)||!secure_launch::protectedChain(parents))return false;
 }
 const auto kind=install_plan::entry(path);
 if(kind==install_plan::Entry::Missing)return true;
 if(kind!=install_plan::Entry::File)return false;
 secure_launch::Handle file(CreateFileW(path.c_str(),GENERIC_READ|READ_CONTROL,0,nullptr,OPEN_EXISTING,
                                       FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
 BY_HANDLE_FILE_INFORMATION info{};
 return file&&GetFileInformationByHandle(file.value,&info)&&info.nNumberOfLinks==1&&
        !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&
        (!requireProtection||secure_launch::protectedObject(file.value,true,false));
}

inline bool removeOwned(const std::wstring& root,bool requireProtection){
 secure_launch::DirectoryChain held;
 const auto parent=root.substr(0,root.find_last_of(L'\\'));
 if(requireProtection&&(!held.open(parent,READ_CONTROL)||!secure_launch::protectedChain(held)))return false;
 if(install_plan::entry(root)==install_plan::Entry::Missing)return true;
 /* The sandbox fixture can open its own directory but cannot pin the system drive. */
 auto folder=secure_launch::DirectoryChain::openDirectory(root,requireProtection?READ_CONTROL:0);
 if(!folder||(requireProtection&&!secure_launch::protectedObject(folder.value,true)))return false;
 if(install_plan::entry(root+L"\\.waymark-setup")!=install_plan::Entry::Missing||
    processIn(root))return false;

 const auto* oldUninstaller=L"Uninstall Waymark.exe";
 const auto list=root+L"\\"+previousFileList;
 if(install_plan::entry(list)!=install_plan::Entry::Missing){
  std::vector<std::wstring> files;
  if(!install_plan::readList(list,files,true)||files.empty())return false;
  files.erase(std::remove_if(files.begin(),files.end(),[&](const std::wstring& file){
   return checked_tools::equal(file,previousFileList)||checked_tools::equal(file,oldUninstaller);
  }),files.end());
  const std::vector<std::wstring> metadata{oldUninstaller,previousFileList};
  const auto ready=[&](const std::wstring& file){return readyToRemove(root,file,requireProtection);};
  if(!std::all_of(files.begin(),files.end(),ready)||!std::all_of(metadata.begin(),metadata.end(),ready))return false;
  install_plan::FinalRemoval final;
  if(!final.open(root,metadata,oldUninstaller,previousFileList)||
     install_plan::removeInstalled(root,files)||!final.remove())return false;
 }else if(install_plan::entry(root+L"\\"+oldUninstaller)!=install_plan::Entry::Missing)return false;

 /* Keep the ancestors pinned while releasing the directory so Windows can remove it. */
 folder.reset();
 if(RemoveDirectoryW(root.c_str()))return true;
 const DWORD error=GetLastError();
 return install_plan::absent(error)||error==ERROR_DIR_NOT_EMPTY;
}

struct Registration {
 HKEY hive;
 std::wstring current,previous;
 REGSAM view;

 bool record(const std::wstring& oldRoot) const {
  HKEY key{};
  if(RegOpenKeyExW(hive,current.c_str(),0,KEY_SET_VALUE|view,&key)!=ERROR_SUCCESS)return false;
  const auto status=RegSetValueExW(key,pendingValue,0,REG_SZ,reinterpret_cast<const BYTE*>(oldRoot.c_str()),
                                   DWORD((oldRoot.size()+1)*sizeof(wchar_t)));
  RegCloseKey(key);
  return status==ERROR_SUCCESS;
 }

 /* Call with the Setup transaction lock held. */
 bool retry(const std::wstring& expected,bool requireProtection=true) const {
  HKEY key{};
  auto status=RegOpenKeyExW(hive,current.c_str(),0,KEY_QUERY_VALUE|KEY_SET_VALUE|view,&key);
  if(status!=ERROR_SUCCESS)return install_plan::absent(status);
  wchar_t path[MAX_PATH]{};
  DWORD bytes=sizeof(path);
  status=RegGetValueW(key,nullptr,pendingValue,RRF_RT_REG_SZ,nullptr,path,&bytes);
  bool done=install_plan::absent(status);
  if(status==ERROR_SUCCESS&&!expected.empty()&&bytes==(wcslen(path)+1)*sizeof(wchar_t)&&
     checked_tools::equal(expected,path)){
   HKEY oldKey{};
   const auto oldStatus=RegOpenKeyExW(hive,previous.c_str(),0,KEY_QUERY_VALUE|view,&oldKey);
   if(oldKey)RegCloseKey(oldKey);
   if(install_plan::absent(oldStatus)&&removeOwned(expected,requireProtection))
    done=RegDeleteValueW(key,pendingValue)==ERROR_SUCCESS;
  }
  RegCloseKey(key);
  return done;
 }
};

inline Registration machineRegistration(bool x64){
 return {HKEY_LOCAL_MACHINE,currentRegistration,previousRegistration,x64?REGSAM(KEY_WOW64_64KEY):REGSAM(0)};
}

inline void retryAtHomeStart(){
 const auto arch=DetectArchitecture(GetProcAddress,GetModuleHandleW);
 if(arch!=SuiteArchitecture::X64&&arch!=SuiteArchitecture::X86)return;
 const SetupLock lock;
 if(lock.acquired()){
  const bool x64=arch==SuiteArchitecture::X64;
  machineRegistration(x64).retry(defaultRoot(x64,L"Waymark"));
 }
}
}
