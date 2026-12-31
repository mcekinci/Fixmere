#pragma once
// Until 0.9.8 Fixmere kept settings under HKCU\Software\Fixmere. Each one moves to %LOCALAPPDATA%\Fixmere\settings.ini
// the first time it is read; forget() then removes the old value, its key and Software\Fixmere once they are empty.
#include <windows.h>
#include <shlwapi.h>
#include <string>
#pragma comment(lib,"shlwapi.lib")
namespace legacy_registry {
inline void forget(const std::wstring& key,const wchar_t* value) {
 RegDeleteKeyValueW(HKEY_CURRENT_USER,key.c_str(),value);
 SHDeleteEmptyKeyW(HKEY_CURRENT_USER,key.c_str());
 const auto parent=key.substr(0,key.find_last_of(L'\\'));
 if(parent!=key&&(parent==L"Software\\Fixmere"||parent==L"Software\\Waymark"))SHDeleteEmptyKeyW(HKEY_CURRENT_USER,parent.c_str());
}
}
