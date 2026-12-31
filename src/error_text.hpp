#pragma once
#include <windows.h>
#include <algorithm>
#include <string>

namespace live {
// Error texts travel as UTF-8 in exceptions, so a folder or volume name keeps its letters. widen also takes a system text in the ANSI code page.
inline std::string narrow(const std::wstring&s){const int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);std::string out(size_t((std::max)(0,n)),'\0');if(n>0)WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),out.data(),n,nullptr,nullptr);return out;}
inline std::wstring widen(const std::string&s){UINT page=CP_UTF8;DWORD flags=MB_ERR_INVALID_CHARS;int n=MultiByteToWideChar(page,flags,s.data(),int(s.size()),nullptr,0);
 if(n<=0){page=CP_ACP;flags=0;n=MultiByteToWideChar(page,flags,s.data(),int(s.size()),nullptr,0);}
 std::wstring out(size_t((std::max)(0,n)),L'\0');if(n>0)MultiByteToWideChar(page,flags,s.data(),int(s.size()),out.data(),n);return out;}
}
