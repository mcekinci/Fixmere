#pragma once
// Read-only facts and checks about an offline Windows installation (Windows Recovery steps 1 and 2).
// Registry hives and BCD stores are copied to a private temporary file before they are opened, so nothing on the
// client's disk is ever loaded or opened for writing.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <windows.h>
#include <winioctl.h>
#include <sddl.h>
#include <objbase.h>
#include <shobjidl.h>
#include <string>
#include <vector>
#include <cwctype>
#include "windows_boot.hpp"
#include "fixmere_local.hpp"
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"uuid.lib")
namespace offline_windows {
enum Level {Good,Note,Warn,Bad};
struct Check {std::wstring name,detail;int level=Note;};
struct Facts {std::wstring product,version,build,edition,shutdown;bool pending=false,readable=false;std::wstring registrySpaceAdvice;};
inline std::wstring lower(std::wstring s){for(auto&c:s)c=wchar_t(towlower(c));return s;}
inline bool exists(const std::wstring&p){return GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES;}
inline unsigned long long fileSize(const std::wstring&p){WIN32_FILE_ATTRIBUTE_DATA a{};if(!GetFileAttributesExW(p.c_str(),GetFileExInfoStandard,&a))return 0;ULARGE_INTEGER n{};n.LowPart=a.nFileSizeLow;n.HighPart=a.nFileSizeHigh;return n.QuadPart;}
inline std::wstring stamp(const FILETIME&t){SYSTEMTIME u{},l{};if(!FileTimeToSystemTime(&t,&u)||!SystemTimeToTzSpecificLocalTime(nullptr,&u,&l))return L"";wchar_t b[32];swprintf_s(b,L"%04u-%02u-%02u %02u:%02u",l.wYear,l.wMonth,l.wDay,l.wHour,l.wMinute);return b;}
inline std::wstring sizeText(unsigned long long b){wchar_t t[32];if(b>=999500000ull)swprintf_s(t,L"%.1f GB",double(b)/1e9);else if(b>=999001ull)swprintf_s(t,L"%.0f MB",double(b)/1e6);else swprintf_s(t,L"%llu KB",(b+999)/1000);return t;}
struct FileHandle {
 HANDLE handle;
 ~FileHandle(){if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);}
};
inline bool fileVersion(HANDLE file,BY_HANDLE_FILE_INFORMATION& out){
 return file!=INVALID_HANDLE_VALUE&&GetFileInformationByHandle(file,&out)&&
   !(out.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}
inline bool fileVersion(const std::wstring& path,BY_HANDLE_FILE_INFORMATION& out){
 FileHandle file{CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
  nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
 return fileVersion(file.handle,out);
}
inline bool sameVersion(const BY_HANDLE_FILE_INFORMATION& a,const BY_HANDLE_FILE_INFORMATION& b){
 return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber&&a.nFileIndexHigh==b.nFileIndexHigh&&a.nFileIndexLow==b.nFileIndexLow&&
  a.nFileSizeHigh==b.nFileSizeHigh&&a.nFileSizeLow==b.nFileSizeLow&&
  !CompareFileTime(&a.ftCreationTime,&b.ftCreationTime)&&!CompareFileTime(&a.ftLastWriteTime,&b.ftLastWriteTime);
}
// A private copy of a hive, loaded as an application hive and discarded afterwards.
struct HiveCopy {
 HKEY key=nullptr;
 DWORD error=ERROR_SUCCESS;
 std::wstring directory,copy;
 DWORD logSpaceError=ERROR_SUCCESS;
 int logsMissed=0; // .LOG1/.LOG2 files that exist but could not be copied: recent changes may be missing
 static bool diskFull(DWORD error){return error==ERROR_DISK_FULL||error==ERROR_HANDLE_DISK_FULL;}
 static std::wstring copySpaceAdvice(DWORD error,uint64_t bytes){
  if(!diskFull(error))return {};
  const auto need=bytes?L"at least "+std::to_wstring((bytes-1)/1000000+1)+L" MB":L"more space";
  return L"Temporary drive is full. Registry copy needs "+need+L" free. Close other offline registry tools and try again.";
 }
 std::wstring spaceAdvice(const std::wstring& path)const{
  if(diskFull(error))return copySpaceAdvice(error,fileSize(path));
  return !key?copySpaceAdvice(logSpaceError,0):std::wstring{};
 }
 static DWORD copyContents(HANDLE input,HANDLE output,bool requireClean){
  if(requireClean){
   BYTE header[12]{};DWORD read=0;
   if(!ReadFile(input,header,sizeof(header),&read,nullptr))return GetLastError();
   if(read!=sizeof(header)||memcmp(header,"regf",4)||memcmp(header+4,header+8,4))return ERROR_REGISTRY_CORRUPT;
   if(!SetFilePointerEx(input,{},nullptr,FILE_BEGIN))return GetLastError();
  }
  struct Buffer {BYTE bytes[65536];~Buffer(){SecureZeroMemory(bytes,sizeof(bytes));}} buffer;
  for(;;){
   DWORD count=0,written=0;
   if(!ReadFile(input,buffer.bytes,sizeof(buffer.bytes),&count,nullptr))return GetLastError();
   if(!count)return ERROR_SUCCESS;
   if(!WriteFile(output,buffer.bytes,count,&written,nullptr))return GetLastError();
   if(written!=count)return ERROR_WRITE_FAULT;
  }
 }
 static DWORD copyHive(const std::wstring& source,const std::wstring& target,bool requireClean=false,uint64_t maxBytes=0){
  FileHandle input{CreateFileW(source.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr)};
  if(input.handle==INVALID_HANDLE_VALUE)return GetLastError();
  BY_HANDLE_FILE_INFORMATION info{};
  if(!fileVersion(input.handle,info))return ERROR_INVALID_DATA;
  if(maxBytes){
   const uint64_t bytes=(uint64_t(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
   if(bytes>maxBytes)return ERROR_FILE_TOO_LARGE;
   BYTE header[4]{};
   DWORD got=0;
   if(!ReadFile(input.handle,header,sizeof(header),&got,nullptr))return GetLastError();
   if(got!=sizeof(header)||memcmp(header,"regf",4))return ERROR_REGISTRY_CORRUPT;
   if(!SetFilePointerEx(input.handle,{},nullptr,FILE_BEGIN))return GetLastError();
  }
  if(RecoveryVolumeGuidPath(source)){
   /* A boot directory on NTFS can redirect to a different disk. Verify the opened file before copying it. */
   wchar_t resolved[32768]{};
   const DWORD length=GetFinalPathNameByHandleW(input.handle,resolved,_countof(resolved),VOLUME_NAME_GUID);
   if(!length||length>=_countof(resolved)||_wcsicmp(resolved,source.c_str()))return ERROR_INVALID_DATA;
  }
  FileHandle output{CreateFileW(target.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
  if(output.handle==INVALID_HANDLE_VALUE)return GetLastError();
  return copyContents(input.handle,output.handle,requireClean);
 }
 HiveCopy()=default;
 // Empties a private copy folder: a hive loaded under HKLM also leaves Hive{...}.TM.blf and .regtrans-ms transaction logs.
 static void emptyFolder(const std::wstring& folder){
  WIN32_FIND_DATAW d{};HANDLE f=FindFirstFileW((folder+L"\\*").c_str(),&d);if(f==INVALID_HANDLE_VALUE)return;
  do{
   if(d.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))continue;
   const auto file=folder+L"\\"+d.cFileName;
   if(d.dwFileAttributes&FILE_ATTRIBUTE_READONLY)SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_NORMAL);
   DeleteFileW(file.c_str());
  }while(FindNextFileW(f,&d));
  FindClose(f);
 }
 // Copies a crashed tool left behind, older than an hour. A loaded hive keeps its file open, so a copy another open
 // tool still uses cannot be opened exclusively and is left alone.
 static void sweepStale(const std::wstring& root){
  WIN32_FIND_DATAW d{};HANDLE f=FindFirstFileW((root+L"Fixmere-Hive-*").c_str(),&d);if(f==INVALID_HANDLE_VALUE)return;
  FILETIME now{};GetSystemTimeAsFileTime(&now);
  const auto age=[&](const FILETIME& t){return (ULARGE_INTEGER{{now.dwLowDateTime,now.dwHighDateTime}}.QuadPart-ULARGE_INTEGER{{t.dwLowDateTime,t.dwHighDateTime}}.QuadPart)/10000000ull;};
  do{
   if((d.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))!=FILE_ATTRIBUTE_DIRECTORY||wcslen(d.cFileName)!=51||age(d.ftCreationTime)<3600)continue;
   GUID id{};if(FAILED(IIDFromString(std::wstring(d.cFileName+13).c_str(),&id)))continue;
   const auto folder=root+d.cFileName;
   privilege(L"SeBackupPrivilege");privilege(L"SeRestorePrivilege");RegUnLoadKeyW(HKEY_LOCAL_MACHINE,d.cFileName); // still loaded after a crash; refused while another tool has it open
   {FileHandle hive{CreateFileW((folder+L"\\Hive").c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
    if(hive.handle==INVALID_HANDLE_VALUE&&GetLastError()!=ERROR_FILE_NOT_FOUND)continue;}
   emptyFolder(folder);
   RemoveDirectoryW(folder.c_str());
  }while(FindNextFileW(f,&d));
  FindClose(f);
 }
 void prepare(const std::wstring& parent){
  wchar_t name[40]{};
  auto root=parent.empty()?fixmere_local::folder(&error):parent;
  if(root.empty())return;
  if(root.back()!=L'\\')root+=L'\\';
  sweepStale(root);
  GUID id{};
  if(FAILED(CoCreateGuid(&id))||!StringFromGUID2(id,name,_countof(name))){error=ERROR_GEN_FAILURE;return;}
  const auto folder=root+L"Fixmere-Hive-"+name;
  PSECURITY_DESCRIPTOR descriptor=nullptr;
  if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;OICI;GA;;;SY)(A;OICI;GA;;;OW)",SDDL_REVISION_1,&descriptor,nullptr)){
   error=GetLastError();return;
  }
  SECURITY_ATTRIBUTES security{sizeof(security),descriptor,FALSE};
  const BOOL created=CreateDirectoryW(folder.c_str(),&security);
  error=created?ERROR_SUCCESS:GetLastError();LocalFree(descriptor);
  if(!created)return;
  directory=folder;copy=directory+L"\\Hive";
 }
 explicit HiveCopy(const std::wstring& hive,DWORD access=KEY_READ,const std::wstring& parent={},bool requireClean=false){
  prepare(parent);
  if(error)return;
  const bool clean=requireClean||(access&KEY_SET_VALUE)!=0;
  error=copyHive(hive,copy,clean);if(error)return;
  if(!clean)copyLogs(hive);
  load(access);
 }
 std::wstring mounted; // the HKLM name the copy is loaded under, if any
 static void privilege(const wchar_t* name){
  HANDLE token=nullptr;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_ADJUST_PRIVILEGES|TOKEN_QUERY,&token))return;
  TOKEN_PRIVILEGES p{};p.PrivilegeCount=1;p.Privileges[0].Attributes=SE_PRIVILEGE_ENABLED;
  if(LookupPrivilegeValueW(nullptr,name,&p.Privileges[0].Luid))AdjustTokenPrivileges(token,FALSE,&p,0,nullptr,nullptr);CloseHandle(token);
 }
 // A hive not closed cleanly (crash, power loss) keeps its newest changes only in .LOG1/.LOG2; read-only copies take
 // them along. Best effort: a missing log leaves the copy as the hive file has it.
 void copyLogs(const std::wstring& hive){
  for(auto suffix:{L".LOG1",L".LOG2"}){
   FileHandle input{CreateFileW((hive+suffix).c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr)};
   if(input.handle==INVALID_HANDLE_VALUE){const DWORD e=GetLastError();if(e!=ERROR_FILE_NOT_FOUND&&e!=ERROR_PATH_NOT_FOUND)++logsMissed;continue;}
   BY_HANDLE_FILE_INFORMATION info{};
   if(!fileVersion(input.handle,info)){++logsMissed;continue;}
   DWORD failed=ERROR_SUCCESS;
   {
    FileHandle output{CreateFileW((copy+suffix).c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
    if(output.handle==INVALID_HANDLE_VALUE){
     const auto code=GetLastError();if(diskFull(code))logSpaceError=code;++logsMissed;continue;
    }
    failed=copyContents(input.handle,output.handle,false);
   }
   if(failed){if(diskFull(failed))logSpaceError=failed;++logsMissed;DeleteFileW((copy+suffix).c_str());}
  }
 }
 // Windows replays those logs only when it loads a hive under HKLM, never as an application hive (both checked in
 // Fixmere PE on a real dirty SOFTWARE hive: 0 against 1009). Elevated, the copy is loaded under HKLM; otherwise, or if
 // that fails, as an application hive.
 void load(DWORD access){
  DWORD mountError=ERROR_SUCCESS;
  if(!directory.empty()){
   privilege(L"SeBackupPrivilege");privilege(L"SeRestorePrivilege");
   const auto name=directory.substr(directory.rfind(L'\\')+1);
   mountError=DWORD(RegLoadKeyW(HKEY_LOCAL_MACHINE,name.c_str(),copy.c_str()));
   if(!mountError){
    mounted=name;error=RegOpenKeyExW(HKEY_LOCAL_MACHINE,name.c_str(),0,access,&key);
    if(error){key=nullptr;unload();}
    return;
   }
  }
  error=RegLoadAppKeyW(copy.c_str(),&key,access,REG_PROCESS_APPKEY,0);
  if(error){key=nullptr;if(diskFull(mountError))error=mountError;}
 }
 // Closes the key and, for an HKLM load, unloads the hive so its file is complete and free.
 DWORD unload(){
  DWORD result=key?DWORD(RegCloseKey(key)):ERROR_SUCCESS;key=nullptr;
  if(!mounted.empty()){const DWORD unloaded=DWORD(RegUnLoadKeyW(HKEY_LOCAL_MACHINE,mounted.c_str()));if(unloaded)return unloaded;mounted.clear();}
  return result;
 }
 bool close(){
  if(key){RegCloseKey(key);key=nullptr;}
  if(directory.empty())return true;
  // The hive may stay locked briefly after its last handle closes.
  for(unsigned attempt=0;attempt<20;++attempt){
   if(!mounted.empty()&&unload()){Sleep(25);continue;}
   emptyFolder(directory);
   if(RemoveDirectoryW(directory.c_str())){directory.clear();return true;}
   Sleep(25);
  }
  return false;
 }
 ~HiveCopy(){close();}
 HiveCopy(const HiveCopy&)=delete;HiveCopy&operator=(const HiveCopy&)=delete;};
inline std::wstring text(HKEY k,const wchar_t*sub,const wchar_t*name){wchar_t b[512]{};DWORD bytes=sizeof(b);return RegGetValueW(k,sub,name,RRF_RT_REG_SZ,nullptr,b,&bytes)==ERROR_SUCCESS?b:L"";}
inline bool number(HKEY k,const wchar_t*sub,const wchar_t*name,DWORD&out){DWORD bytes=sizeof(out);return RegGetValueW(k,sub,name,RRF_RT_REG_DWORD,nullptr,&out,&bytes)==ERROR_SUCCESS;}
// How the read-only registry viewer shows a value.
inline const wchar_t*typeName(DWORD t){switch(t){case REG_SZ:return L"REG_SZ";case REG_EXPAND_SZ:return L"REG_EXPAND_SZ";case REG_MULTI_SZ:return L"REG_MULTI_SZ";case REG_DWORD:return L"REG_DWORD";case REG_QWORD:return L"REG_QWORD";case REG_NONE:return L"REG_NONE";default:return L"REG_BINARY";}}
inline std::wstring valueText(DWORD type,const BYTE*data,DWORD size){const auto*w=reinterpret_cast<const wchar_t*>(data);const size_t chars=size/2;
 if(type==REG_SZ||type==REG_EXPAND_SZ)return std::wstring(w,wcsnlen(w,chars));
 if(type==REG_MULTI_SZ){std::wstring out;for(size_t i=0;i<chars&&w[i];){std::wstring part(w+i,wcsnlen(w+i,chars-i));out+=(out.empty()?L"":L"  |  ")+part;i+=part.size()+1;}return out;}
 if(type==REG_DWORD&&size>=4){DWORD v=0;memcpy(&v,data,4);wchar_t b[40];swprintf_s(b,L"0x%08lx (%lu)",v,v);return b;}
 if(type==REG_QWORD&&size>=8){unsigned long long v=0;memcpy(&v,data,8);wchar_t b[64];swprintf_s(b,L"0x%016llx (%llu)",v,v);return b;}
 std::wstring out;for(DWORD i=0;i<size&&i<64;++i){wchar_t b[4];swprintf_s(b,L"%02x ",data[i]);out+=b;}if(size>64)out+=L"... ("+std::to_wstring(size)+L" bytes)";return out;}
// Edition, version, build, last shutdown and pending updates of the Windows folder (D:\Windows).
inline Facts read(const std::wstring&windows){Facts f;
 {const auto path=windows+L"\\System32\\config\\SOFTWARE";HiveCopy soft(path);if(soft.key){f.readable=true;const wchar_t*cv=L"Microsoft\\Windows NT\\CurrentVersion";f.product=text(soft.key,cv,L"ProductName");f.edition=text(soft.key,cv,L"EditionID");f.version=text(soft.key,cv,L"DisplayVersion");if(f.version.empty())f.version=text(soft.key,cv,L"ReleaseId");
  f.build=text(soft.key,cv,L"CurrentBuild");DWORD ubr=0;if(!f.build.empty()&&number(soft.key,cv,L"UBR",ubr))f.build+=L"."+std::to_wstring(ubr);
  if(_wtoi(f.build.c_str())>=22000)if(auto at=f.product.find(L"Windows 10");at!=std::wstring::npos)f.product.replace(at,10,L"Windows 11"); // Windows 11 still says "Windows 10" here
  HKEY pending{};if(RegOpenKeyExW(soft.key,L"Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\RebootPending",0,KEY_READ,&pending)==ERROR_SUCCESS){f.pending=true;RegCloseKey(pending);}}
  else f.registrySpaceAdvice=soft.spaceAdvice(path);}
 f.pending=f.pending||exists(windows+L"\\WinSxS\\pending.xml");
 {const auto path=windows+L"\\System32\\config\\SYSTEM";HiveCopy sys(path);if(sys.key){DWORD current=1;number(sys.key,L"Select",L"Current",current);wchar_t set[64];swprintf_s(set,L"ControlSet%03lu\\Control\\Windows",current);FILETIME t{};DWORD bytes=sizeof(t);
  if(RegGetValueW(sys.key,set,L"ShutdownTime",RRF_RT_REG_BINARY,nullptr,&t,&bytes)==ERROR_SUCCESS&&bytes==sizeof(t))f.shutdown=stamp(t);}
  else if(f.registrySpaceAdvice.empty())f.registrySpaceAdvice=sys.spaceAdvice(path);}
 if(f.product.empty())f.product=L"Windows";return f;}
// ---------- checks ----------
struct HiveState {bool present=false,valid=false,dirty=false;};
inline HiveState hive(const std::wstring&path){HiveState s;HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);if(h==INVALID_HANDLE_VALUE)return s;s.present=true;BYTE head[512]{};DWORD got=0;
 if(ReadFile(h,head,sizeof(head),&got,nullptr)&&got==sizeof(head)&&!memcmp(head,"regf",4)){LARGE_INTEGER n{};GetFileSizeEx(h,&n);s.valid=n.QuadPart>=8192;DWORD a=0,b=0;memcpy(&a,head+4,4);memcpy(&b,head+8,4);s.dirty=a!=b;}CloseHandle(h);return s;}
inline Check systemFiles(const std::wstring&windows){std::wstring missing;for(auto f:{L"System32\\ntoskrnl.exe",L"System32\\hal.dll",L"System32\\winload.efi",L"System32\\winload.exe"})if(!fileSize(windows+L"\\"+f))missing+=(missing.empty()?L"":L", ")+std::wstring(f);
 return missing.empty()?Check{L"Windows start-up files",L"The kernel, HAL and boot loaders are present.",Good}:Check{L"Windows start-up files",L"Missing or empty: "+missing+L". Repair Windows files (SFC) can restore them.",Bad};}
inline Check registry(const std::wstring&windows,const Facts& facts={}){std::wstring damaged,dirty;int backups=0;for(auto name:{L"SYSTEM",L"SOFTWARE",L"SAM",L"SECURITY",L"DEFAULT"}){auto s=hive(windows+L"\\System32\\config\\"+name);if(!s.valid)damaged+=(damaged.empty()?L"":L", ")+std::wstring(name);else if(s.dirty)dirty+=(dirty.empty()?L"":L", ")+std::wstring(name);if(fileSize(windows+L"\\System32\\config\\RegBack\\"+name)>=8192)++backups;}
 const std::wstring regback=backups==5?L" Backup copies are in RegBack.":L" There are no RegBack copies (normal since Windows 10 version 1803).";
 const auto& advice=facts.registrySpaceAdvice;
 const auto extra=advice.empty()?std::wstring{}:L" "+advice;
 if(!damaged.empty())return {L"Registry",L"Missing or damaged: "+damaged+L"."+regback+extra,Bad};
 if(!dirty.empty())return {L"Registry",L"Not closed cleanly: "+dirty+L". Windows replays its logs at the next start; this alone is not damage."+regback+extra,advice.empty()?Note:Warn};
 if(!advice.empty())return {L"Registry",advice,Warn};
 return {L"Registry",L"All five registry files are present and readable."+regback,Good};}
inline Check pending(const Facts&f){
 if(!f.pending&&!f.readable&&!f.registrySpaceAdvice.empty())
  return {L"Pending updates",L"The update status could not be checked while the temporary drive is full.",Note};
 return f.pending?Check{L"Pending updates",L"Updates are waiting to finish. A failed update often causes a restart loop; reverting the pending actions is a repair option.",Warn}:Check{L"Pending updates",L"No updates are waiting to finish.",Good};}
inline Check fileSystem(const std::wstring&windows){const std::wstring device=L"\\\\.\\"+windows.substr(0,2);HANDLE h=CreateFileW(device.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
 if(h==INVALID_HANDLE_VALUE)return {L"File system",L"The volume could not be queried (Windows Recovery needs administrator rights for this check).",Note};ULONG dirty=0;DWORD got=0;const bool ok=DeviceIoControl(h,FSCTL_IS_VOLUME_DIRTY,nullptr,0,&dirty,sizeof(dirty),&got,nullptr)!=FALSE;CloseHandle(h);
 if(!ok)return {L"File system",L"The volume did not report its state.",Note};return dirty&VOLUME_IS_DIRTY?Check{L"File system",L"The volume is marked dirty. Run CHKDSK /F on "+windows.substr(0,2)+L" before other repairs.",Warn}:Check{L"File system",L"The volume is not marked dirty.",Good};}
inline Check freeSpace(const std::wstring&windows){ULARGE_INTEGER free{};if(!GetDiskFreeSpaceExW((windows.substr(0,3)).c_str(),&free,nullptr,nullptr))return {L"Free space",L"Free space is unknown.",Note};const auto f=free.QuadPart;
 return f<2000000000ull?Check{L"Free space",sizeText(f)+L" free. Windows needs at least 2 GB to start and update; free some space first.",Bad}:f<8000000000ull?Check{L"Free space",sizeText(f)+L" free. Updates and SFC may run short of space.",Warn}:Check{L"Free space",sizeText(f)+L" free.",Good};}
// What reading the root of a locked BitLocker volume returns (FVE_E_LOCKED_VOLUME); such a drive gets its own card.
inline bool lockedByBitLocker(DWORD error){return error==0x80310000u;}
// Drivers whose file was created in the 7 days before a crash, newest first: a new GPU, chipset or security driver is
// the usual suspect, and Fixmere Crash Analyzer then confirms it.
inline std::vector<std::wstring> driversBefore(const std::wstring&windows,FILETIME crash){auto u=[](FILETIME t){return (unsigned long long)t.dwHighDateTime<<32|t.dwLowDateTime;};const auto end=u(crash),week=7ull*24*3600*10000000ull;
 std::vector<std::pair<unsigned long long,std::wstring>> found;WIN32_FIND_DATAW d{};HANDLE f=FindFirstFileW((windows+L"\\System32\\drivers\\*.sys").c_str(),&d);if(f!=INVALID_HANDLE_VALUE){do{const auto t=u(d.ftCreationTime);if(t<=end&&end-t<=week)found.push_back({t,d.cFileName});}while(FindNextFileW(f,&d));FindClose(f);}
 std::sort(found.rbegin(),found.rend());std::vector<std::wstring> names;for(auto&x:found)names.push_back(x.second);return names;}
inline Check crashDumps(const std::wstring&windows){WIN32_FIND_DATAW d{};int count=0;FILETIME newest{};HANDLE f=FindFirstFileW((windows+L"\\Minidump\\*.dmp").c_str(),&d);if(f!=INVALID_HANDLE_VALUE){do{++count;if(CompareFileTime(&d.ftLastWriteTime,&newest)>0)newest=d.ftLastWriteTime;}while(FindNextFileW(f,&d));FindClose(f);}
 const bool full=exists(windows+L"\\MEMORY.DMP");if(!count&&!full)return {L"Crash dumps",L"No crash dumps were saved.",Good};
 std::wstring added;if(count){const auto recent=driversBefore(windows,newest);for(size_t i=0;i<recent.size()&&i<5;++i)added+=(i?L", ":L"")+recent[i];if(recent.size()>5)added+=L" and "+std::to_wstring(recent.size()-5)+L" more";if(!added.empty())added=L" Drivers added in the 7 days before it: "+added+L".";}
 return {L"Crash dumps",std::to_wstring(count)+(count==1?L" small dump":L" small dumps")+(count?L", newest "+stamp(newest):L"")+(full?L"; a full MEMORY.DMP is present":L"")+L"."+added+L" Fixmere Crash Analyzer can help identify the driver involved.",Note};}
inline Check repairFiles(const std::wstring&windows){const bool templ=fileSize(windows+L"\\System32\\config\\BCD-Template")>0,efi=fileSize(windows+L"\\Boot\\EFI\\bootmgfw.efi")>0,bios=fileSize(windows+L"\\Boot\\PCAT\\bootmgr")>0;
 return templ&&(efi||bios)?Check{L"Boot repair files",L"This Windows has what boot repair needs (BCD template, "+std::wstring(efi?L"UEFI":L"")+(efi&&bios?L" and ":L"")+(bios?L"BIOS":L"")+L" boot manager).",Good}:Check{L"Boot repair files",L"The BCD template or boot manager files are missing, so boot files cannot be rebuilt from this Windows.",Warn};}
// ---------- boot configuration (bcdedit /enum all /v on a copy of each store) ----------
// The first line of every entry is its identifier. Only that name is translated ("Bezeichner" on German Windows), so it is read by place.
struct BcdEntry {std::wstring type,id,description,device,osdevice,path,defaultId,systemroot;};
inline std::wstring trim(std::wstring s){while(!s.empty()&&iswspace(s.back()))s.pop_back();size_t a=0;while(a<s.size()&&iswspace(s[a]))++a;return s.substr(a);}
inline std::vector<BcdEntry> parseBcd(const std::wstring&output){std::vector<BcdEntry> list;std::vector<std::wstring> lines;for(size_t at=0;at<=output.size();){auto end=output.find(L'\n',at);if(end==std::wstring::npos)end=output.size();auto line=output.substr(at,end-at);if(!line.empty()&&line.back()==L'\r')line.pop_back();lines.push_back(line);at=end+1;}
 for(size_t i=0;i<lines.size();++i){if(i+1<lines.size()&&lines[i+1].rfind(L"---",0)==0&&!trim(lines[i]).empty()){list.push_back({trim(lines[i])});++i;continue;}if(list.empty()||lines[i].empty()||iswspace(lines[i][0]))continue;
  auto space=lines[i].find(L' ');if(space==std::wstring::npos)continue;auto key=lower(lines[i].substr(0,space));auto value=trim(lines[i].substr(space));auto&e=list.back();
  if(e.id.empty())e.id=lower(value);else if(key==L"description")e.description=value;else if(key==L"device")e.device=lower(value);else if(key==L"osdevice")e.osdevice=lower(value);else if(key==L"path")e.path=lower(value);else if(key==L"default")e.defaultId=lower(value);else if(key==L"systemroot")e.systemroot=lower(value);}
 return list;}
enum class BcdLocation { SameDisk, OtherDisk, Unknown };
inline BcdLocation bcdLocation(const RecoveryLayoutDiskIdentity& target,const RecoveryLayoutDiskIdentity& store){
 if(!target.bytes||!store.bytes)return BcdLocation::Unknown;
 if(target.number!=store.number)return BcdLocation::OtherDisk;
 return target.matches(store)?BcdLocation::SameDisk:BcdLocation::Unknown;
}
// Judges one store's text against the target Windows drive ("d:").
inline Check judgeBcd(const std::wstring&store,const std::wstring&output,const std::wstring&drive,BcdLocation location=BcdLocation::SameDisk){
 if(location!=BcdLocation::SameDisk)return {L"Boot configuration",L"The store at "+store+L" could not be used to verify this Windows. "+
  (location==BcdLocation::OtherDisk?L"It is on another physical disk.":L"Its physical disk could not be matched to this Windows."),Warn};
 auto entries=parseBcd(output);const auto letter=L"partition="+lower(drive);const BcdEntry*manager=nullptr;for(auto&e:entries)if(e.id==L"{9dea862c-5cdd-4e70-acc1-f32b344d4795}")manager=&e;
 if(entries.empty()||!manager)return {L"Boot configuration",L"The boot configuration at "+store+L" could not be read. Rebuilding the boot files creates a new one.",Bad};
 // "boot" is the partition the store was loaded from: this Windows when the store is on its own drive (one-partition BIOS installs).
 const bool storeHere=store.size()>=2&&lower(store.substr(0,2))==lower(drive);
 int dead=0;const BcdEntry*mine=nullptr;for(auto&e:entries){if(storeHere&&e.osdevice==L"boot"&&!mine){mine=&e;continue;}if(e.osdevice.rfind(L"partition=",0)!=0)continue;const auto target=e.osdevice.substr(10);if(e.osdevice!=letter&&target.size()==2&&target[1]==L':'&&!exists(target+L"\\Windows\\System32"))++dead;if(e.osdevice==letter&&!mine)mine=&e;}
 const std::wstring extra=dead?L" "+std::to_wstring(dead)+(dead==1?L" entry points":L" entries point")+L" to a Windows that is no longer there.":L"";
 if(!mine)return {L"Boot configuration",L"No boot entry starts the Windows on "+drive+L". Rebuild the boot files for it."+extra,Bad};
 if(manager->defaultId!=mine->id)return {L"Boot configuration",L"The Windows on "+drive+L" is in the boot menu (\u201C"+mine->description+L"\u201D) but is not the default."+extra,Warn};
 return {L"Boot configuration",L"The boot manager starts this Windows by default (\u201C"+mine->description+L"\u201D, "+store+L")."+extra,dead?Warn:Good};}
// Returns whether the tool launched. The exit code is ERROR_TIMEOUT if capture exceeded its deadline.
inline bool capture(const std::wstring&tool,std::wstring arguments,std::wstring&output,DWORD timeoutMs=30000,DWORD*exitCode=nullptr){SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};HANDLE read=nullptr,write=nullptr;if(!CreatePipe(&read,&write,&sa,0))return false;SetHandleInformation(read,HANDLE_FLAG_INHERIT,0);
 STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESTDHANDLES;si.hStdOutput=si.hStdError=write;si.hStdInput=nullptr;PROCESS_INFORMATION pi{};std::wstring line=L"\""+tool+L"\" "+arguments;
 const BOOL started=CreateProcessW(tool.c_str(),line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi);CloseHandle(write);if(!started){CloseHandle(read);return false;}
 std::string bytes;char buffer[4096];DWORD status=ERROR_GEN_FAILURE;
 const auto until=GetTickCount64()+timeoutMs;
 for(;;){
  const auto now=GetTickCount64();
  if(now>=until){
   status=ERROR_TIMEOUT;
   if(TerminateProcess(pi.hProcess,ERROR_TIMEOUT))WaitForSingleObject(pi.hProcess,INFINITE);
   break;
  }
  DWORD avail=0,got=0;
  if(PeekNamedPipe(read,nullptr,0,nullptr,&avail,nullptr)&&avail&&ReadFile(read,buffer,sizeof(buffer),&got,nullptr)&&got){
   bytes.append(buffer,got);continue;
  }
  const auto waited=WaitForSingleObject(pi.hProcess,DWORD((std::min)(50ull,until-now)));
  if(waited==WAIT_FAILED)break;
  if(waited==WAIT_OBJECT_0&&!(PeekNamedPipe(read,nullptr,0,nullptr,&avail,nullptr)&&avail)){
   if(!GetExitCodeProcess(pi.hProcess,&status))status=ERROR_GEN_FAILURE;
   break;
  }
 }
 CloseHandle(read);if(exitCode)*exitCode=status;CloseHandle(pi.hThread);CloseHandle(pi.hProcess);output.assign(size_t(MultiByteToWideChar(CP_OEMCP,0,bytes.data(),int(bytes.size()),nullptr,0)),L'\0');MultiByteToWideChar(CP_OEMCP,0,bytes.data(),int(bytes.size()),output.data(),int(output.size()));return true;}
inline Check judgeBcdEnumeration(const std::wstring& store,const std::wstring& output,const std::wstring& drive,
 DWORD copyError,bool started,DWORD code,const std::wstring& storeName={}){
 const auto& name=storeName.empty()?store:storeName;
 if(!copyError&&started&&code==ERROR_SUCCESS)return judgeBcd(name,output,drive);
 const auto space=HiveCopy::copySpaceAdvice(copyError,fileSize(store));
 const auto reason=!space.empty()?space:copyError?L"The store could not be copied.":!started?L"BCDEdit could not be started.":
  code==ERROR_TIMEOUT?L"BCDEdit enumeration timed out.":L"BCDEdit exited with code "+std::to_wstring(code)+L".";
 return {L"Boot configuration",L"The store at "+name+L" could not be verified. "+reason,Warn};
}
struct BootMedia {
 std::wstring runningRoot,sourceRoot;
 bool allows(const std::wstring& root,UINT type,DWORD flags,bool hasPeImage)const{
  return type!=DRIVE_CDROM&&!(flags&FILE_READ_ONLY_VOLUME)&&
   _wcsicmp(root.c_str(),runningRoot.c_str())&&_wcsicmp(root.c_str(),sourceRoot.c_str())&&
   (runningRoot.empty()||!hasPeImage);
 }
 bool eligible(const std::wstring& root)const{
  const auto type=GetDriveTypeW(root.c_str());
  if(type==DRIVE_CDROM)return false;
  DWORD flags=0;
  if(GetVolumeInformationW(root.c_str(),nullptr,0,nullptr,nullptr,&flags,nullptr,0)&&
     (flags&FILE_READ_ONLY_VOLUME))return false;
  /* Some PE images never populate PEBootRamdiskSourceDrive. Recognize the standard boot media layout too. */
  const bool hasPeImage=!runningRoot.empty()&&exists(root+L"sources\\boot.wim")&&exists(root+L"boot\\boot.sdi");
  return allows(root,type,flags,hasPeImage);
 }
};
inline BootMedia bootMedia(bool winPe){
 if(!winPe)return {};
 BootMedia media{L"X:\\",{}};
 wchar_t system[MAX_PATH]{};
 const UINT length=GetSystemWindowsDirectoryW(system,_countof(system));
 if(length>=3&&length<_countof(system)&&system[1]==L':'&&system[2]==L'\\')media.runningRoot.assign(system,3);
 wchar_t source[8]{};DWORD size=sizeof(source);
 if(RegGetValueW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control",L"PEBootRamdiskSourceDrive",
     RRF_RT_REG_SZ,nullptr,source,&size)==ERROR_SUCCESS&&iswalpha(source[0])&&
     (!source[1]||source[1]==L':'))media.sourceRoot={source[0],L':',L'\\'};
 return media;
}
struct QuietBootProbe {
 DWORD previous=0;
 const bool changed=SetThreadErrorMode(GetThreadErrorMode()|SEM_FAILCRITICALERRORS,&previous)!=FALSE;
 ~QuietBootProbe(){if(changed)SetThreadErrorMode(previous,nullptr);}
};
// GPT EFI System Partitions and active MBR partitions, lettered or not (in WinPE the EFI
// partition usually has no letter). root is empty for an unlettered one.
struct BootVolume {std::wstring volume,root;bool uefi=false;};
inline std::vector<BootVolume> bootVolumes(DWORD disk=MAXDWORD){
 std::vector<BootVolume> out;wchar_t name[64]{};
 const GUID esp={0xc12a7328,0xf81f,0x11d2,{0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b}};
 HANDLE find=FindFirstVolumeW(name,_countof(name));if(find==INVALID_HANDLE_VALUE)return out;
 do{
  const std::wstring volume=name;
  FileHandle device{CreateFileW(volume.substr(0,volume.size()-1).c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)};
  VOLUME_DISK_EXTENTS extents{};PARTITION_INFORMATION_EX part{};DWORD got=0;
  if(device.handle==INVALID_HANDLE_VALUE||!DeviceIoControl(device.handle,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,nullptr,0,&extents,sizeof(extents),&got,nullptr)||
     got<sizeof(extents)||extents.NumberOfDiskExtents!=1||(disk!=MAXDWORD&&extents.Extents[0].DiskNumber!=disk)||
     !DeviceIoControl(device.handle,IOCTL_DISK_GET_PARTITION_INFO_EX,nullptr,0,&part,sizeof(part),&got,nullptr)||got<sizeof(part))continue;
  const bool uefi=part.PartitionStyle==PARTITION_STYLE_GPT&&IsEqualGUID(part.Gpt.PartitionType,esp);
  if(!uefi&&!(part.PartitionStyle==PARTITION_STYLE_MBR&&part.Mbr.BootIndicator))continue;
  std::vector<wchar_t> paths(512);DWORD length=0;std::wstring root;
  BOOL listed=GetVolumePathNamesForVolumeNameW(name,paths.data(),DWORD(paths.size()),&length);
  if(!listed&&GetLastError()==ERROR_MORE_DATA&&length>paths.size()){
   paths.resize(length);
   listed=GetVolumePathNamesForVolumeNameW(name,paths.data(),DWORD(paths.size()),&length);
  }
  if(listed)for(const wchar_t* at=paths.data();*at;at+=wcslen(at)+1){
   if(wcslen(at)==3&&iswalpha(at[0])&&at[1]==L':'&&at[2]==L'\\'){root=at;break;}
  }
  out.push_back({volume,root,uefi});
 }while(FindNextVolumeW(find,name,_countof(name)));
 FindVolumeClose(find);return out;
}
template<class Eligible,class Present>
inline std::vector<std::wstring> collectBcdStores(DWORD drives,const std::vector<BootVolume>& partitions,
 Eligible eligible,Present present){
 std::vector<std::wstring> stores;
 auto addStore=[&](const std::wstring& root,bool uefi){
  auto store=Recovery::StorePath(root,uefi);
  if(std::find(stores.begin(),stores.end(),store)!=stores.end())return true;
  if(!present(store))return false;
  stores.push_back(std::move(store));
  return true;
 };
 for(unsigned i=0;i<26;++i)if(drives&(1u<<i)){
  const std::wstring root{wchar_t(L'A'+i),L':',L'\\'};
  if(!eligible(root))continue;
  for(bool uefi:{true,false})addStore(root,uefi);
 }
 for(const auto& volume:partitions){
  if(!volume.root.empty()){
   if(!eligible(volume.root)||addStore(volume.root,volume.uefi))continue;
  }
  if(eligible(volume.volume))addStore(volume.volume,volume.uefi);
 }
 return stores;
}
inline std::wstring bcdStoreName(const std::wstring& store,DWORD disk,const std::vector<BootVolume>& partitions){
 if(!RecoveryVolumeGuidPath(store))return store;
 for(const auto& part:partitions)
  if(!part.root.empty()&&_wcsnicmp(part.volume.c_str(),store.c_str(),49)==0)return part.root+store.substr(49);
 const bool efi=_wcsnicmp(store.c_str()+49,L"EFI\\",4)==0;
 const std::wstring partition=efi?L"the EFI partition":L"the system partition";
 return disk==MAXDWORD?partition:partition+L" on Disk "+std::to_wstring(disk);
}
inline bool bcdStartsWindows(const std::wstring& output,const std::wstring& windows){
 const auto target=Recovery::Lower(windows);
 const auto entries=parseBcd(output);
 return std::any_of(entries.begin(),entries.end(),[&](const auto& entry){
  return !entry.id.empty()&&Recovery::LoaderWindows({entry.id,entry.osdevice,{},entry.systemroot})==target;
 });
}
struct BcdProbe {Check check;bool enumerated=false,startsTarget=false;};
// Only a store on the identified Windows disk can pass. Other stores can explain a cross-disk boot dependency.
template<class Locate,class Fixed,class Name,class Read>
inline Check checkBcdStores(const std::vector<std::wstring>& stores,Locate locate,
 const RecoveryLayoutDiskIdentity& target,Fixed fixed,Name name,Read read){
 Check best{L"Boot configuration",L"",Bad},unverified,unknown;
 std::vector<std::pair<const std::wstring*,RecoveryLayoutDiskIdentity>> elsewhere;
 for(const auto& store:stores){
  const auto disk=locate(store);
  const auto location=bcdLocation(target,disk);
  if(location==BcdLocation::OtherDisk){
   if(fixed(store))elsewhere.emplace_back(&store,disk);
   continue;
  }
  if(location==BcdLocation::Unknown){
   if(unknown.detail.empty())unknown=judgeBcd(name(store,disk.bytes?disk.number:MAXDWORD),L"",L"",location);
   continue;
  }
  auto readout=read(store,disk,false);
  if(!readout.enumerated){
   if(unverified.detail.empty())unverified=std::move(readout.check);
   continue;
  }
  if(readout.check.level<best.level||best.detail.empty())best=std::move(readout.check);
  if(best.level==Good)break;
 }
 if(!best.detail.empty())return best;
 if(!unverified.detail.empty())return unverified;
 if(!elsewhere.empty()){
  Check fallback;
  for(const auto& candidate:elsewhere){
   const auto& store=*candidate.first;
   const auto& disk=candidate.second;
   const auto label=name(store,disk.number);
   const auto readout=read(store,disk,true);
   if(readout.enumerated&&readout.startsTarget)
    return {L"Boot configuration",L"The store at "+label+L" starts this Windows but is on another physical disk (Disk "+
     std::to_wstring(disk.number)+L"), so the PC must start from that disk.",Warn};
   if(fallback.detail.empty())fallback=judgeBcd(label,L"",L"",BcdLocation::OtherDisk);
  }
  return fallback;
 }
 if(!unknown.detail.empty())return unknown;
 return {L"Boot configuration",L"No boot configuration was found on an eligible system partition.",Warn};
}
inline Check bootConfiguration(const std::wstring&windows,const std::wstring&system32){
 const QuietBootProbe quiet;
 const auto media=bootMedia(RecoveryWinPE());
 const auto targetDisk=RecoveryReadLayoutDisk(windows);
 const auto partitions=targetDisk.bytes?bootVolumes():std::vector<BootVolume>{};
 const auto stores=collectBcdStores(GetLogicalDrives(),partitions,
  [&](const std::wstring& root){return media.eligible(root);},
  [](const std::wstring& store){return fileSize(store)!=0;});
 const auto drive=windows.substr(0,2);
 const auto name=[&](const std::wstring& store,DWORD disk){return bcdStoreName(store,disk,partitions);};
 ULONGLONG fallbackDeadline=0;
 return checkBcdStores(stores,RecoveryReadLayoutDisk,targetDisk,[](const std::wstring& store){
   return GetDriveTypeW(store.substr(0,RecoveryVolumeGuidPath(store)?49:3).c_str())==DRIVE_FIXED;
  },name,[&](const std::wstring& store,const RecoveryLayoutDiskIdentity& disk,bool crossDisk)->BcdProbe{
   const auto label=name(store,disk.number);
   if(crossDisk){
    const auto now=GetTickCount64();
    if(!fallbackDeadline)fallbackDeadline=now+5000;
    if(now>=fallbackDeadline)return {};
   }
   if(!disk.matches(RecoveryReadLayoutDisk(store))||!targetDisk.matches(RecoveryReadLayoutDisk(windows)))
    return {judgeBcd(label,L"",drive,BcdLocation::Unknown)};
   HiveCopy copy;copy.prepare({});
   constexpr uint64_t maxFallbackStoreBytes=16ull*1024*1024;
   const auto copyError=copy.error?copy.error:
    HiveCopy::copyHive(store,copy.copy,false,crossDisk?maxFallbackStoreBytes:0);
   if(!disk.matches(RecoveryReadLayoutDisk(store))||!targetDisk.matches(RecoveryReadLayoutDisk(windows)))
    return {judgeBcd(label,L"",drive,BcdLocation::Unknown)};
   DWORD timeout=30000;
   if(crossDisk){
    const auto now=GetTickCount64();
    if(now>=fallbackDeadline)return {};
    timeout=DWORD((std::min)(2000ull,fallbackDeadline-now));
   }
   std::wstring output;
   DWORD code=ERROR_GEN_FAILURE;
   const bool started=!copyError&&capture(system32+L"\\bcdedit.exe",L"/store \""+copy.copy+L"\" /enum all /v",output,timeout,&code);
   const bool enumerated=started&&code==ERROR_SUCCESS;
   if(crossDisk){
    const bool matched=enumerated&&bcdStartsWindows(output,windows)&&
     disk.matches(RecoveryReadLayoutDisk(store))&&targetDisk.matches(RecoveryReadLayoutDisk(windows));
    return {{},enumerated,matched};
   }
   return {judgeBcdEnumeration(store,output,drive,copyError,started,code,label),enumerated};
  });
}
inline std::vector<Check> diagnose(const std::wstring&windows,const Facts&facts,const std::wstring&system32){return {bootConfiguration(windows,system32),systemFiles(windows),registry(windows,facts),pending(facts),fileSystem(windows),freeSpace(windows),crashDumps(windows),repairFiles(windows)};}
}
