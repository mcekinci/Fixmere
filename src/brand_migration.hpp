#pragma once
#include <windows.h>
#include <string>
#include <cstring>
#pragma comment(lib,"advapi32.lib")

namespace brand_migration {
inline constexpr wchar_t previousName[]=L"Waymark";
inline constexpr wchar_t currentName[]=L"Fixmere";
inline bool missing(DWORD code){return code==ERROR_FILE_NOT_FOUND||code==ERROR_PATH_NOT_FOUND;}
inline bool directory(DWORD attrs){
 return attrs!=INVALID_FILE_ATTRIBUTES&&(attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))==FILE_ATTRIBUTE_DIRECTORY;
}
// Prefer the new location; a same-volume rename preserves security and is atomic.
inline std::wstring folder(const std::wstring& parent,const wchar_t* current,const wchar_t* previous,
                           decltype(&MoveFileExW) move=MoveFileExW){
 if(parent.empty())return {};
 const auto base=parent.back()==L'\\'?parent:parent+L'\\';
 const auto next=base+current,old=base+previous;
 const auto present=GetFileAttributesW(next.c_str());
 if(directory(present))return next;
 const bool vacant=present==INVALID_FILE_ATTRIBUTES&&missing(GetLastError());
 const auto prior=GetFileAttributesW(old.c_str());
 if(prior==INVALID_FILE_ATTRIBUTES)return vacant&&missing(GetLastError())?next:std::wstring{};
 if(!directory(prior))return {};
 if(!vacant)return old;
 if(move(old.c_str(),next.c_str(),MOVEFILE_WRITE_THROUGH))return next;
 return directory(GetFileAttributesW(next.c_str()))?next:old;
}
inline std::wstring localHome(const std::wstring& local){return folder(local,currentName,previousName);}
inline std::wstring localHome(){
 wchar_t local[32768]{};
 const auto length=GetEnvironmentVariableW(L"LOCALAPPDATA",local,_countof(local));
 if(length<3||length>=_countof(local)||local[1]!=L':'||local[2]!=L'\\')return {};
 return localHome(std::wstring(local,length));
}
using RegistryRename=LSTATUS(WINAPI*)(HKEY,LPCWSTR,LPCWSTR);
inline std::wstring registry(HKEY parent,const wchar_t* current,const wchar_t* previous,
                             RegistryRename rename=nullptr){
 HKEY key{};
 auto status=RegOpenKeyExW(parent,current,0,KEY_QUERY_VALUE,&key);
 if(status==ERROR_SUCCESS){RegCloseKey(key);return current;}
 if(!missing(DWORD(status)))return previous;
 status=RegOpenKeyExW(parent,previous,0,KEY_QUERY_VALUE,&key);
 if(status==ERROR_SUCCESS)RegCloseKey(key);
 else if(missing(DWORD(status)))return current;
 else return previous;
 if(!rename){
  const auto address=GetProcAddress(GetModuleHandleW(L"advapi32.dll"),"RegRenameKey");
  static_assert(sizeof(rename)==sizeof(address));
  std::memcpy(&rename,&address,sizeof(rename));
 }
 if(rename&&rename(parent,previous,current)==ERROR_SUCCESS)return current;
 if(RegOpenKeyExW(parent,current,0,KEY_QUERY_VALUE,&key)==ERROR_SUCCESS){RegCloseKey(key);return current;}
 return previous;
}
inline std::wstring userRegistry(){
 HKEY software{};
 if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software",0,KEY_READ|KEY_WRITE,&software)!=ERROR_SUCCESS&&
    RegOpenKeyExW(HKEY_CURRENT_USER,L"Software",0,KEY_READ,&software)!=ERROR_SUCCESS)return L"Software\\Fixmere";
 const auto name=registry(software,currentName,previousName);
 RegCloseKey(software);
 return L"Software\\"+name;
}
}
