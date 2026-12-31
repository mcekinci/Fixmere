#pragma once
#include <windows.h>
#include "brand_migration.hpp"
#include <string>
#pragma comment(lib, "advapi32.lib")

namespace fixmere_local {
inline std::wstring folder(DWORD* error = nullptr) {
 if (error) *error = ERROR_PATH_NOT_FOUND;
 const auto root=brand_migration::localHome();
 if(root.empty())return {};
 if (!CreateDirectoryW(root.c_str(), nullptr)) {
  const DWORD code = GetLastError();
  if (code != ERROR_ALREADY_EXISTS) {
   if (error) *error = code;
   return {};
  }
 }
 const DWORD attrs = GetFileAttributesW(root.c_str());
 if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY) || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return {};
 if (error) *error = ERROR_SUCCESS;
 return root;
}
// The one settings file every Fixmere tool shares; empty when Local AppData is unusable.
inline std::wstring settingsFile() {
 const auto root = folder();
 return root.empty() ? root : root + L"\\settings.ini";
}
// Keep the same lock for clear, uninstall and read/merge/replace. Pin the directories
// against rename while working and never follow a junction into another store.
struct HealthFiles {
 std::wstring path;
 HANDLE root=INVALID_HANDLE_VALUE,dir=INVALID_HANDLE_VALUE,lock=INVALID_HANDLE_VALUE;
 HealthFiles()=default;
 HealthFiles(const HealthFiles&)=delete;
 static void close(HANDLE& h){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);h=INVALID_HANDLE_VALUE;}
 ~HealthFiles(){close(lock);close(dir);close(root);}
 static bool pin(HANDLE& h,const std::wstring& p,bool create){
  if(create&&!CreateDirectoryW(p.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
  h=CreateFileW(p.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
  BY_HANDLE_FILE_INFORMATION i{};
  return h!=INVALID_HANDLE_VALUE&&GetFileInformationByHandle(h,&i)&&(i.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)
         &&!(i.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT);
 }
 bool open(bool create,const wchar_t* product=nullptr){
  wchar_t local[32768]{};
  DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",local,_countof(local));
  if(n<3||n>=_countof(local)||local[1]!=L':'||local[2]!=L'\\')return false;
  path.assign(local,n);
  if(path.back()==L'\\')path.pop_back();
  for(size_t end=path.find(L'\\',3);;end=path.find(L'\\',end+1)){
   auto part=path.substr(0,end);
   auto a=GetFileAttributesW(part.c_str());
   if(a==INVALID_FILE_ATTRIBUTES||(a&FILE_ATTRIBUTE_REPARSE_POINT))return false;
   if(end==path.npos)break;
  }
  path=product?path+L"\\"+product:brand_migration::localHome(path);if(path.empty())return false;
  if(!pin(root,path,create))return false;
  path+=L"\\DriveHealth";
  if(!pin(dir,path,create))return false;
  for(int i=0;i<25;++i){
   lock=CreateFileW((path+L"\\history.lock").c_str(),DELETE,0,nullptr,CREATE_NEW,
                    FILE_FLAG_DELETE_ON_CLOSE|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
   if(lock!=INVALID_HANDLE_VALUE)return true;
   if(GetLastError()!=ERROR_FILE_EXISTS&&GetLastError()!=ERROR_ACCESS_DENIED)return false;
   Sleep(10);
  }
  return false;
 }
 std::wstring file(bool temp=false)const{return path+(temp?L"\\history-v1.tmp":L"\\history-v1.dat");}
 static bool removeFile(const std::wstring& p){
  auto a=GetFileAttributesW(p.c_str());
  if(a==INVALID_FILE_ATTRIBUTES)return GetLastError()==ERROR_FILE_NOT_FOUND||GetLastError()==ERROR_PATH_NOT_FOUND;
  return !(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&DeleteFileW(p.c_str());
 }
};
inline bool clearHealth(const wchar_t* product=nullptr){
 HealthFiles f;
 if(!f.open(false,product))return GetLastError()==ERROR_FILE_NOT_FOUND||GetLastError()==ERROR_PATH_NOT_FOUND;
 if(!f.removeFile(f.file(true))||!f.removeFile(f.file()))return false;
 f.close(f.lock);f.close(f.dir);RemoveDirectoryW(f.path.c_str());
 return true;
}
// Remove both versions' settings and drive history. Leave other tool records in place.
// Unlike folder(), it never creates the Fixmere folder. False when something could not be removed.
inline bool removeSettings() {
 bool ok=clearHealth(brand_migration::currentName);
 ok=clearHealth(brand_migration::previousName)&&ok;
 for(const auto* name:{L"Software\\Fixmere",L"Software\\Waymark"}){
  const auto status=RegDeleteTreeW(HKEY_CURRENT_USER,name);
  ok=(status==ERROR_SUCCESS||brand_migration::missing(DWORD(status)))&&ok;
 }
 wchar_t local[32768]{};
 const DWORD count = GetEnvironmentVariableW(L"LOCALAPPDATA", local, _countof(local));
 if(count&&count<_countof(local)){
  const std::wstring base(local,count);
  for(const auto* name:{brand_migration::currentName,brand_migration::previousName}){
   const auto directory=base+L"\\"+name;
   if(brand_migration::directory(GetFileAttributesW(directory.c_str())))
    ok=HealthFiles::removeFile(directory+L"\\settings.ini")&&ok;
  }
 }
 return ok;
}
}
