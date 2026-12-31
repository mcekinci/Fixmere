#define NOMINMAX
#include <windows.h>
#include "startup_measure.hpp"
#include "../ui/publisher.hpp"
#include "../../../src/fixmere_uninstaller_core.hpp"
#include <sddl.h>
#include <winevt.h>
#include <map>
#include <mutex>
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"wevtapi.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
namespace startup_insight {
namespace {
std::wstring userSid(){
 HANDLE token=nullptr;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return {};
 BYTE data[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};DWORD size=0;wchar_t* text=nullptr;std::wstring out;
 if(GetTokenInformation(token,TokenUser,data,sizeof(data),&size)&&ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data)->User.Sid,&text)){out=text;LocalFree(text);}
 CloseHandle(token);return out;
}
std::uint64_t ticks(const FILETIME& t){return (static_cast<std::uint64_t>(t.dwHighDateTime)<<32)|t.dwLowDateTime;}
std::wstring utf16File(const std::wstring& path){
 const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);if(file==INVALID_HANDLE_VALUE)return {};
 LARGE_INTEGER size{};std::wstring text;DWORD got=0;
 if(GetFileSizeEx(file,&size)&&size.QuadPart>2&&size.QuadPart<=static_cast<LONGLONG>(maxRecordChars*2)){text.resize(static_cast<std::size_t>(size.QuadPart/2));if(!ReadFile(file,text.data(),static_cast<DWORD>(text.size()*2),&got,nullptr))got=0;text.resize(got/2);}
 CloseHandle(file);if(!text.empty()&&text[0]==0xfeff)text.erase(0,1);return text;
}
struct Event {EVT_HANDLE value=nullptr;~Event(){if(value)EvtClose(value);}};
std::uint64_t isoTime(const std::wstring& text){SYSTEMTIME t{};if(swscanf_s(text.c_str(),L"%4hu-%2hu-%2huT%2hu:%2hu:%2hu",&t.wYear,&t.wMonth,&t.wDay,&t.wHour,&t.wMinute,&t.wSecond)!=6)return 0;FILETIME f{};return SystemTimeToFileTime(&t,&f)?ticks(f):0;}
// Gone for certain: a full path on a fixed drive whose file or folder does not exist. Anything unclear is not "missing".
bool gone(const std::wstring& path){
 if(path.size()<4||path[1]!=L':'||GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return false;
#ifndef _WIN64
 BOOL wow=FALSE;if(IsWow64Process(GetCurrentProcess(),&wow)&&wow)return false; /* a 32-bit program sees another System32 */
#endif
 if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES)return false;const auto error=GetLastError();return error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND;
}
// The program's own icon, read as data: nothing in the file runs. Kept for the life of the window, one per program.
std::shared_ptr<void> logo(const std::wstring& path){
 static std::mutex lock;static std::map<std::wstring,std::shared_ptr<void>> known;
 if(path.size()<4||path[1]!=L':'||GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)return {};
 std::lock_guard<std::mutex> guard(lock);const auto key=lower(path);if(const auto found=known.find(key);found!=known.end())return found->second;
 const HDC screen=GetDC(nullptr);const int size=MulDiv(24,screen?GetDeviceCaps(screen,LOGPIXELSX):96,96);if(screen)ReleaseDC(nullptr,screen);
 HICON icon=nullptr;UINT id=0;if(PrivateExtractIconsW(path.c_str(),0,size,size,&icon,&id,1,0)!=1)icon=nullptr;
 return known[key]=icon?std::shared_ptr<void>(icon,[](void* p){DestroyIcon(static_cast<HICON>(p));}):std::shared_ptr<void>{};
}
}
std::vector<Record> readRecords(){
 std::vector<Record> out;const auto sid=userSid();wchar_t windows[MAX_PATH]{};const auto length=GetSystemWindowsDirectoryW(windows,MAX_PATH);if(sid.empty()||!length||length>=MAX_PATH)return out;
#ifdef _WIN64
 const auto folder=std::wstring(windows)+L"\\System32\\WDI\\LogFiles\\StartupInfo\\";
#else
 BOOL wow=FALSE;IsWow64Process(GetCurrentProcess(),&wow);const auto folder=std::wstring(windows)+(wow?L"\\Sysnative":L"\\System32")+L"\\WDI\\LogFiles\\StartupInfo\\";
#endif
 WIN32_FIND_DATAW found{};const HANDLE search=FindFirstFileW((folder+sid+L"_*.xml").c_str(),&found);if(search==INVALID_HANDLE_VALUE)return out;
 std::vector<std::pair<std::uint64_t,std::wstring>> files;
 do{if(!(found.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)))files.emplace_back(ticks(found.ftLastWriteTime),found.cFileName);}while(files.size()<4096&&FindNextFileW(search,&found));
 FindClose(search);std::sort(files.rbegin(),files.rend());if(files.size()>16)files.resize(16); /* the newest ones: Windows lists them by name */
 for(const auto& file:files)out.push_back(parseRecord(utf16File(folder+file.second),file.first));
 std::sort(out.begin(),out.end(),[](const Record& a,const Record& b){return a.when>b.when;});return out;
}
Timing readTiming(){
 Timing out;Event query;query.value=EvtQuery(nullptr,L"Microsoft-Windows-Diagnostics-Performance/Operational",L"*[System[(EventID=100 or EventID=101 or EventID=109)]]",EvtQueryChannelPath|EvtQueryReverseDirection);
 if(!query.value){out.error=GetLastError();return out;}
 out.read=true;std::map<std::wstring,Slow> slow;std::vector<wchar_t> xml(8192);
 for(unsigned n=0;n<1000&&out.boots.size()<60;++n){
  EVT_HANDLE raw=nullptr;DWORD got=0,used=0,count=0;if(!EvtNext(query.value,1,&raw,2000,0,&got)){const auto error=GetLastError();if(error!=ERROR_NO_MORE_ITEMS)out.error=error;break;}
  Event event;event.value=raw;
  if(!EvtRender(nullptr,raw,EvtRenderEventXml,static_cast<DWORD>(xml.size()*sizeof(wchar_t)),xml.data(),&used,&count)){
   if(GetLastError()!=ERROR_INSUFFICIENT_BUFFER||used>1u<<20)continue;
   xml.resize(used/sizeof(wchar_t)+1);if(!EvtRender(nullptr,raw,EvtRenderEventXml,static_cast<DWORD>(xml.size()*sizeof(wchar_t)),xml.data(),&used,&count))continue;}
  const std::wstring text(xml.data());
  if(text.find(L">100</EventID>")!=text.npos){
   const auto ms=detail::number(eventData(text,L"BootTime"));const auto when=isoTime(eventData(text,L"BootStartTime"));
   if(ms&&ms<3600000&&when&&eventData(text,L"BootIsRebootAfterInstall")!=L"true")out.boots.push_back({when,static_cast<std::uint32_t>(ms)});
  }else{auto name=eventData(text,L"FriendlyName");const auto file=eventData(text,L"Name");if(name.find_first_not_of(L" \t\r\n\x00A0")==name.npos)name=file; /* some programs have a blank name */
   if(!name.empty()){auto& s=slow[lower(file.empty()?name:file)];if(s.name.empty())s.name=name;++s.times;}}
 }
 for(auto& s:slow)out.slow.push_back(std::move(s.second));
 std::stable_sort(out.slow.begin(),out.slow.end(),[](const Slow& a,const Slow& b){return a.times>b.times;});std::stable_sort(out.boots.begin(),out.boots.end(),[](const Boot& a,const Boot& b){return a.when>b.when;});
 return out;
}
void advise(startup_ui::Inventory& data,const std::vector<Record>& records){
 for(auto& entry:data.entries){
  auto& i=entry.insight;if(startup_ui::systemItem(entry))continue;
  i.program=std::holds_alternative<startup_core::RegistryId>(entry.snapshot.id)?startup_ui::programOf(entry.command):entry.publisherImages.empty()?std::wstring{}:entry.publisherImages.front();
  i.missing=gone(i.program);i.logo=logo(i.program);i.use=measured(records,i.program);
  Facts facts;facts.name=entry.name;facts.program=i.program;facts.publisher=entry.company;facts.missing=i.missing;facts.unsignedFile=i.unsignedFile;
  fixmere_uninstaller::Program program;program.name=entry.name;program.publisher=entry.company;facts.unwanted=fixmere_uninstaller::unwantedReason(program);
  i.advice=advise(facts);
  if(i.returned)i.advice={Kind::Look,L"It put its own start entry back"};
 }
}
void fill(startup_ui::Inventory& data,const std::function<bool()>& stop){if(stop&&stop())return;advise(data,readRecords());if(stop&&stop())return;data.timing=readTiming();}
}
