#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "process_extras.hpp"
#include <bcrypt.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wintrust.h>
#include <softpub.h>
#include <mscat.h>
#include <wincrypt.h>
#include <psapi.h>
#include <winevt.h>
#include <shobjidl.h>
#include <appmodel.h>
#include <dxgi.h>
#include <algorithm>
#include <winternl.h>
#include <cstring>
#include "../../../src/runtime_home.hpp"
#include "../../../src/bench_log.hpp"
#include <memory>
#pragma comment(lib,"pdh.lib")
#pragma comment(lib,"iphlpapi.lib")
#pragma comment(lib,"wintrust.lib")
#pragma comment(lib,"crypt32.lib")
#pragma comment(lib,"ws2_32.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"wevtapi.lib")
#pragma comment(lib,"version.lib")
#pragma comment(lib,"shell32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"advapi32.lib")
namespace processes_ui::extras {
bool parseInstance(const std::wstring& instance,DWORD& pid,std::wstring& engine){
 if(instance.compare(0,4,L"pid_")!=0)return false;std::size_t i=4;unsigned long long value=0;bool digits=false;
 while(i<instance.size()&&instance[i]>=L'0'&&instance[i]<=L'9'){value=value*10+static_cast<unsigned>(instance[i]-L'0');if(value>0xFFFFFFFFull)return false;digits=true;++i;}
 if(!digits)return false;pid=static_cast<DWORD>(value);const auto at=instance.find(L"_engtype_");engine=at==std::wstring::npos?std::wstring():instance.substr(at+9);return true;
}
std::uint64_t instanceGpu(const std::wstring& instance){
 const auto at=instance.find(L"_luid_0x");unsigned long high=0,low=0;
 return at!=std::wstring::npos&&swscanf_s(instance.c_str()+at,L"_luid_0x%8lx_0x%8lx",&high,&low)==2?static_cast<std::uint64_t>(high)<<32|low:0;
}
// Names from DXGI, loaded only when it is there: Windows PE may lack it, and Monitor must still open.
static std::vector<Adapter> readAdapters(const std::set<std::uint64_t>& used){
 std::vector<Adapter> out;const HMODULE library=LoadLibraryExW(L"dxgi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!library)return out;
 using Create=HRESULT(WINAPI*)(REFIID,void**);const auto create=reinterpret_cast<Create>(reinterpret_cast<void*>(GetProcAddress(library,"CreateDXGIFactory1")));IDXGIFactory1* factory=nullptr;
 if(create&&SUCCEEDED(create(__uuidof(IDXGIFactory1),reinterpret_cast<void**>(&factory)))){
  IDXGIAdapter1* adapter=nullptr;for(UINT i=0;i<32&&SUCCEEDED(factory->EnumAdapters1(i,&adapter));++i){
   DXGI_ADAPTER_DESC1 d{};if(SUCCEEDED(adapter->GetDesc1(&d))){
    const auto id=static_cast<std::uint64_t>(static_cast<DWORD>(d.AdapterLuid.HighPart))<<32|d.AdapterLuid.LowPart;const bool software=(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)!=0;
    /* a virtual display lists itself as a GPU but runs nothing and has no memory of its own */
    const bool real=software||used.count(id)||d.DedicatedVideoMemory>=(256u<<20);
    if(real&&std::none_of(out.begin(),out.end(),[&](const Adapter& a){return a.id==id;}))out.push_back({id,std::wstring(d.Description,wcsnlen(d.Description,128)),software});}
   adapter->Release();}
  factory->Release();}
 FreeLibrary(library);return out;
}
void addEngine(Gpu& gpu,const std::wstring& engine,double percent){
 if(percent<0.0)return;if(engine==L"3D")gpu.engine3d+=percent;else if(engine.compare(0,5,L"Video")==0)gpu.video+=percent;else if(engine==L"Copy")gpu.copy+=percent;else gpu.other+=percent;
}
bool readCrashes(std::map<std::wstring,Crashes>& out){
 out.clear();
 const std::wstring query=L"*[System[Provider[@Name='Application Error' or @Name='Application Hang'] and (EventID=1000 or EventID=1002) and TimeCreated[timediff(@SystemTime) <= "+std::to_wstring(static_cast<unsigned long long>(verdicts::CrashDays)*86400000ull)+L"]]]";
 const EVT_HANDLE results=EvtQuery(nullptr,L"Application",query.c_str(),EvtQueryChannelPath|EvtQueryReverseDirection);if(!results)return false;
 // Windows 11 names the event data, Windows 10 does not, so it is read by its place: the program first, the faulting module fourth (event 1000).
 LPCWSTR paths[]={L"Event/System/EventID"};
 const EVT_HANDLE values=EvtCreateRenderContext(1,paths,EvtRenderContextValues),user=EvtCreateRenderContext(0,nullptr,EvtRenderContextUser);
 if(!values||!user){if(values)EvtClose(values);if(user)EvtClose(user);EvtClose(results);return false;}
 // Modules are counted case-insensitively (the log writes ntdll.dll and NTDLL.DLL); the first spelling seen is shown.
 std::map<std::wstring,std::map<std::wstring,std::pair<int,std::wstring>>> modules;std::vector<BYTE> buffer(4096);int seen=0;EVT_HANDLE events[64];DWORD got=0;
 while(seen<2000&&EvtNext(results,64,events,1000,0,&got)){
  for(DWORD i=0;i<got;++i){
   DWORD count=0;const auto render=[&](EVT_HANDLE context){DWORD used=0;count=0;
    if(EvtRender(context,events[i],EvtRenderEventValues,static_cast<DWORD>(buffer.size()),buffer.data(),&used,&count))return true;
    if(GetLastError()!=ERROR_INSUFFICIENT_BUFFER)return false;
    buffer.resize(used);return EvtRender(context,events[i],EvtRenderEventValues,static_cast<DWORD>(buffer.size()),buffer.data(),&used,&count)!=FALSE;};
   const auto value=[&](DWORD at){return reinterpret_cast<const EVT_VARIANT*>(buffer.data())+at;};
   const auto textAt=[&](DWORD at)->std::wstring{return at<count&&value(at)->Type==EvtVarTypeString&&value(at)->StringVal?value(at)->StringVal:L"";};
   const unsigned id=render(values)&&count&&value(0)->Type==EvtVarTypeUInt16?value(0)->UInt16Val:0u;
   if(id&&render(user))if(const auto program=verdicts::lower(textAt(0));!program.empty()){
    if(id==1000){++out[program].crashes;if(const auto module=textAt(3);!module.empty()){auto& m=modules[program][verdicts::lower(module)];++m.first;if(m.second.empty())m.second=module;}}
    else if(id==1002)++out[program].hangs;
   }
   EvtClose(events[i]);++seen;
  }
 }
 // EvtNext ends with ERROR_NO_MORE_ITEMS when the log was read to the end; a timeout or failure leaves the counts short.
 if(seen<2000&&GetLastError()!=ERROR_NO_MORE_ITEMS){EvtClose(values);EvtClose(user);EvtClose(results);out.clear();return false;}
 for(const auto& [program,list]:modules){int best=0;for(const auto& [key,n]:list)if(n.first>best){best=n.first;out[program].module=n.second;}}
 EvtClose(values);EvtClose(user);EvtClose(results);return true;
}
struct Reader::State {PDH_HQUERY query=nullptr;PDH_HCOUNTER engine=nullptr,pagesIn=nullptr,idle=nullptr,transfer=nullptr;bool ok=false,primed=false;
 std::set<std::uint64_t> gpus;std::vector<Adapter> adapters;ULONGLONG crashesAt=0;bool crashesRead=false;std::map<std::wstring,Crashes> crashes;};
Reader::Reader():state_(new State){
 if(PdhOpenQueryW(nullptr,0,&state_->query)!=ERROR_SUCCESS){state_->query=nullptr;return;}
 state_->ok=PdhAddEnglishCounterW(state_->query,L"\\GPU Engine(*)\\Utilization Percentage",0,&state_->engine)==ERROR_SUCCESS;
 // Pressure counters are optional one by one: a counter Windows does not offer stays unread.
 if(PdhAddEnglishCounterW(state_->query,L"\\Memory\\Pages Input/sec",0,&state_->pagesIn)!=ERROR_SUCCESS)state_->pagesIn=nullptr;
 if(PdhAddEnglishCounterW(state_->query,L"\\PhysicalDisk(_Total)\\% Idle Time",0,&state_->idle)!=ERROR_SUCCESS)state_->idle=nullptr;
 if(PdhAddEnglishCounterW(state_->query,L"\\PhysicalDisk(_Total)\\Avg. Disk sec/Transfer",0,&state_->transfer)!=ERROR_SUCCESS)state_->transfer=nullptr;
}
Reader::~Reader(){if(state_->query)PdhCloseQuery(state_->query);delete state_;}
template<class Visit> static bool each(PDH_HCOUNTER counter,Visit visit){
 DWORD bytes=0,count=0;auto status=PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE|PDH_FMT_NOCAP100,&bytes,&count,nullptr);if(status!=static_cast<PDH_STATUS>(PDH_MORE_DATA))return status==ERROR_SUCCESS;
 std::vector<BYTE> buffer(bytes);auto items=reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());status=PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE|PDH_FMT_NOCAP100,&bytes,&count,items);if(status!=ERROR_SUCCESS)return false;
 for(DWORD i=0;i<count;++i)if(items[i].szName&&(items[i].FmtValue.CStatus==PDH_CSTATUS_VALID_DATA||items[i].FmtValue.CStatus==PDH_CSTATUS_NEW_DATA))visit(std::wstring(items[i].szName),items[i].FmtValue.doubleValue);return true;
}
static void connections(Reading& out){
 const auto table=[](ULONG family,auto read,auto visit)->bool{DWORD size=0;if(read(nullptr,&size,FALSE,family)!=ERROR_INSUFFICIENT_BUFFER)return false;for(int tries=0;tries<3;++tries){std::vector<BYTE> buffer(size+1024);size=static_cast<DWORD>(buffer.size());const auto status=read(buffer.data(),&size,FALSE,family);if(status==NO_ERROR){visit(buffer.data());return true;}if(status!=ERROR_INSUFFICIENT_BUFFER)return false;}return false;};
 const auto tcp=[](PVOID b,PDWORD s,BOOL o,ULONG f){return GetExtendedTcpTable(b,s,o,f,TCP_TABLE_OWNER_PID_ALL,0);};const auto udp=[](PVOID b,PDWORD s,BOOL o,ULONG f){return GetExtendedUdpTable(b,s,o,f,UDP_TABLE_OWNER_PID,0);};
 const auto add=[&](DWORD pid,DWORD state,unsigned short port,bool listening){auto& n=out.net[pid];if(state==MIB_TCP_STATE_ESTAB)++n.established;if(listening){++n.listening;if(std::find(n.ports.begin(),n.ports.end(),port)==n.ports.end()&&n.ports.size()<32)n.ports.push_back(port);}};
 // Windows hands ports from 49152 up to programs that only send, so those are not a service waiting for callers.
 const auto udpPort=[&](DWORD pid,unsigned short port){add(pid,0,port,port<49152);};
 bool any=table(AF_INET,tcp,[&](BYTE* b){auto t=reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(b);for(DWORD i=0;i<t->dwNumEntries;++i){const auto& r=t->table[i];add(r.dwOwningPid,r.dwState,ntohs(static_cast<u_short>(r.dwLocalPort)),r.dwState==MIB_TCP_STATE_LISTEN);}});
 any=table(AF_INET6,tcp,[&](BYTE* b){auto t=reinterpret_cast<MIB_TCP6TABLE_OWNER_PID*>(b);for(DWORD i=0;i<t->dwNumEntries;++i){const auto& r=t->table[i];add(r.dwOwningPid,r.dwState,ntohs(static_cast<u_short>(r.dwLocalPort)),r.dwState==MIB_TCP_STATE_LISTEN);}})||any;
 any=table(AF_INET,udp,[&](BYTE* b){auto t=reinterpret_cast<MIB_UDPTABLE_OWNER_PID*>(b);for(DWORD i=0;i<t->dwNumEntries;++i)udpPort(t->table[i].dwOwningPid,ntohs(static_cast<u_short>(t->table[i].dwLocalPort)));})||any;
 any=table(AF_INET6,udp,[&](BYTE* b){auto t=reinterpret_cast<MIB_UDP6TABLE_OWNER_PID*>(b);for(DWORD i=0;i<t->dwNumEntries;++i)udpPort(t->table[i].dwOwningPid,ntohs(static_cast<u_short>(t->table[i].dwLocalPort)));})||any;
 out.netRead=any;
}
NetworkCounters readAdapters(){
 // Count each active physical interface once. Virtual switches can expose the same bytes a second time.
 MIB_IF_TABLE2* raw=nullptr;
 if(GetIfTable2(&raw)!=NO_ERROR||!raw)return {};
 std::unique_ptr<MIB_IF_TABLE2,decltype(&FreeMibTable)> adapters(raw,FreeMibTable);
 NetworkCounters out;out.source=NetworkSource::PhysicalAdapters;out.at=GetTickCount64();
 for(ULONG i=0;i<adapters->NumEntries;++i){const auto& a=adapters->Table[i];
  if(a.InterfaceAndOperStatusFlags.HardwareInterface&&a.OperStatus==IfOperStatusUp&&a.Type!=IF_TYPE_SOFTWARE_LOOPBACK)
   out.adapters.emplace(a.InterfaceLuid.Value,Octets{a.InOctets,a.OutOctets});
 }
 return out;
}
static double single(PDH_HCOUNTER counter){PDH_FMT_COUNTERVALUE value{};if(!counter||PdhGetFormattedCounterValue(counter,PDH_FMT_DOUBLE|PDH_FMT_NOCAP100,nullptr,&value)!=ERROR_SUCCESS||(value.CStatus!=PDH_CSTATUS_VALID_DATA&&value.CStatus!=PDH_CSTATUS_NEW_DATA))return -1.0;return value.doubleValue;}
// Handles, GDI and USER objects and private bytes of every process this account can query (no administrator rights needed
// for its own processes; protected ones stay unread).
static void readThreadStates(Reading& out){
 using Query=NTSTATUS(NTAPI*)(SYSTEM_INFORMATION_CLASS,PVOID,ULONG,PULONG);
 const auto address=GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQuerySystemInformation");
 Query query=nullptr;std::memcpy(&query,&address,sizeof(query));
 if(!query)return;
 ULONG size=128*1024;
 for(int attempt=0;attempt<4&&size<=16*1024*1024;++attempt){
  std::vector<BYTE> data(size);ULONG needed=0;
  if(query(SystemProcessInformation,data.data(),size,&needed)<0){if(needed<=size)return;size=needed;continue;}
  const auto end=std::min<std::size_t>(size,needed?needed:size);
  for(std::size_t offset=0;offset+sizeof(SYSTEM_PROCESS_INFORMATION)<=end;){
   const auto* p=reinterpret_cast<const SYSTEM_PROCESS_INFORMATION*>(data.data()+offset);
   const auto available=p->NextEntryOffset?p->NextEntryOffset:end-offset;
   if(available<sizeof(*p)||available>end-offset)break;
   const auto pid=static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(p->UniqueProcessId));
   if(pid==4){auto& count=out.counts[4];if(count.handles<0.0)count.handles=p->HandleCount;}
   else if(pid&&p->NumberOfThreads&&p->NumberOfThreads<=(available-sizeof(*p))/sizeof(SYSTEM_THREAD_INFORMATION)){
    const auto* threads=reinterpret_cast<const SYSTEM_THREAD_INFORMATION*>(p+1);
    constexpr ULONG waiting=5,suspended=5,wrSuspended=12;
    if(std::all_of(threads,threads+p->NumberOfThreads,[=](const auto& t){
     return t.ThreadState==waiting&&(t.WaitReason==suspended||t.WaitReason==wrSuspended);
    }))out.suspended.insert(pid);
   }
   if(!p->NextEntryOffset)break;
   offset+=p->NextEntryOffset;
  }
  return;
 }
}
void readCounts(Reading& out){
 std::vector<DWORD> pids(4096);DWORD bytes=0;if(!K32EnumProcesses(pids.data(),static_cast<DWORD>(pids.size()*sizeof(DWORD)),&bytes))return;pids.resize(bytes/sizeof(DWORD));
 for(const DWORD pid:pids){if(!pid)continue;HANDLE h=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!h)continue;Counts c;DWORD n=0;
  if(GetProcessHandleCount(h,&n))c.handles=n;
  SetLastError(ERROR_SUCCESS);const DWORD gdi=GetGuiResources(h,GR_GDIOBJECTS);if(gdi||GetLastError()==ERROR_SUCCESS)c.gdi=gdi;
  SetLastError(ERROR_SUCCESS);const DWORD user=GetGuiResources(h,GR_USEROBJECTS);if(user||GetLastError()==ERROR_SUCCESS)c.user=user;
  PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);if(GetProcessMemoryInfo(h,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m)))c.privateMB=static_cast<double>(m.PrivateUsage)/1048576.0;
  CloseHandle(h);out.counts[pid]=c;}
 readThreadStates(out);
}
// Visible top-level windows by process; Windows marks a window not responding after about 5 s without an answer.
// It then lays a "Ghost" window of Desktop Window Manager over it: skipped, or that program would be named instead of the hung one.
void readWindows(Reading& out){
 out.windowsRead=EnumWindows([](HWND w,LPARAM p)->BOOL{if(!IsWindowVisible(w)||GetWindow(w,GW_OWNER))return TRUE;wchar_t kind[8]{};if(GetClassNameW(w,kind,8)&&!wcscmp(kind,L"Ghost"))return TRUE;DWORD pid=0;GetWindowThreadProcessId(w,&pid);if(!pid)return TRUE;
  auto& map=*reinterpret_cast<std::map<DWORD,bool>*>(p);auto& hung=map[pid];hung=hung||IsHungAppWindow(w);return TRUE;},reinterpret_cast<LPARAM>(&out.windows))!=FALSE;
}
void readServices(Reading& out){
 SC_HANDLE manager=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_ENUMERATE_SERVICE);if(!manager)return;
 DWORD needed=0,returned=0,resume=0;std::vector<BYTE> buffer;
 for(int attempt=0;attempt<3;++attempt){
  if(EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_ACTIVE,buffer.empty()?nullptr:buffer.data(),static_cast<DWORD>(buffer.size()),&needed,&returned,&resume,nullptr)){
   const auto* s=reinterpret_cast<const ENUM_SERVICE_STATUS_PROCESSW*>(buffer.data());
   for(DWORD i=0;i<returned;++i){const DWORD pid=s[i].ServiceStatusProcess.dwProcessId;if(!pid||!s[i].lpServiceName)continue;auto& names=out.services[pid];if(!names.empty())names+=L", ";names+=s[i].lpServiceName;}
   out.servicesRead=true;break;}
  if(GetLastError()!=ERROR_MORE_DATA||needed>16u*1024u*1024u)break;
  buffer.assign(static_cast<std::size_t>(needed)+4096u,0);resume=0;out.services.clear();}
 CloseServiceHandle(manager);
}
Reading Reader::read(){
 Reading out;connections(out);readCounts(out);readWindows(out);readServices(out);
 // The crash history changes slowly: read it at the first call and then every 10 minutes.
 if(!state_->crashesAt||GetTickCount64()-state_->crashesAt>=10*verdicts::Minute){state_->crashesRead=readCrashes(state_->crashes);state_->crashesAt=GetTickCount64();}
 out.crashesRead=state_->crashesRead;out.crashes=state_->crashes;
 if(state_->query&&PdhCollectQueryData(state_->query)==ERROR_SUCCESS){
  const bool fresh=!state_->primed;state_->primed=true; // rates need two collections
  if(!fresh){const double idle=single(state_->idle),transfer=single(state_->transfer);
   out.pressure={single(state_->pagesIn),idle<0.0?-1.0:(std::max)(0.0,100.0-(std::min)(idle,100.0)),transfer<0.0?-1.0:transfer*1000.0};}
  if(!fresh&&state_->ok){const bool engines=each(state_->engine,[&](const std::wstring& name,double value){DWORD pid=0;std::wstring engine;if(parseInstance(name,pid,engine))addEngine(out.gpu[pid][instanceGpu(name)],engine,value);});out.gpuRead=engines;
   /* ask for names again only when a new GPU shows up: a docked one, or one that restarted */
   const auto before=state_->gpus.size();for(const auto& process:out.gpu)for(const auto& g:process.second)state_->gpus.insert(g.first);
   if(state_->gpus.size()!=before)state_->adapters=readAdapters(state_->gpus);out.adapters=state_->adapters;}
 }
 return out;
}
namespace {
struct Verify {WINTRUST_DATA data{};GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;LONG status=TRUST_E_NOSIGNATURE;std::wstring publisher;
 void run(){data.cbStruct=sizeof(data);data.dwUIChoice=WTD_UI_NONE;data.fdwRevocationChecks=WTD_REVOKE_NONE;data.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL|WTD_REVOCATION_CHECK_NONE;data.dwStateAction=WTD_STATEACTION_VERIFY;
  status=WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE),&action,&data);
  if(status==ERROR_SUCCESS)if(auto provider=WTHelperProvDataFromStateData(data.hWVTStateData))if(auto signer=WTHelperGetProvSignerFromChain(provider,0,FALSE,0))if(signer->csCertChain&&signer->pasCertChain&&signer->pasCertChain[0].pCert){wchar_t name[256]{};const auto cert=signer->pasCertChain[0].pCert;
   char organisation[]=szOID_ORGANIZATION_NAME;
   if(CertGetNameStringW(cert,CERT_NAME_ATTR_TYPE,0,organisation,name,256)>1||
      CertGetNameStringW(cert,CERT_NAME_SIMPLE_DISPLAY_TYPE,0,nullptr,name,256)>1)publisher=name;}
  data.dwStateAction=WTD_STATEACTION_CLOSE;WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE),&action,&data);}
};
// A catalog that lists the file's hash (Windows' own files are mostly signed this way). SHA-256 first, SHA-1 for older catalogs.
bool catalog(const std::wstring& path,HANDLE file,verdicts::Trust& out){
 using Acquire2=BOOL(WINAPI*)(HCATADMIN*,const GUID*,PCWSTR,PCCERT_STRONG_SIGN_PARA,DWORD);using Hash2=BOOL(WINAPI*)(HCATADMIN,HANDLE,DWORD*,BYTE*,DWORD);
 const auto module=GetModuleHandleW(L"wintrust.dll");const auto acquire2=module?reinterpret_cast<Acquire2>(reinterpret_cast<void*>(GetProcAddress(module,"CryptCATAdminAcquireContext2"))):nullptr;const auto hash2=module?reinterpret_cast<Hash2>(reinterpret_cast<void*>(GetProcAddress(module,"CryptCATAdminCalcHashFromFileHandle2"))):nullptr;
 for(int pass=0;pass<2;++pass){
  HCATADMIN admin=nullptr;const bool strong=pass==0;if(strong&&!(acquire2&&hash2))continue;
  if(!(strong?acquire2(&admin,nullptr,BCRYPT_SHA256_ALGORITHM,nullptr,0):CryptCATAdminAcquireContext(&admin,nullptr,0)))continue;
  DWORD size=0;std::vector<BYTE> hash;SetFilePointer(file,0,nullptr,FILE_BEGIN);
  if(strong?hash2(admin,file,&size,nullptr,0)||GetLastError()==ERROR_INSUFFICIENT_BUFFER:CryptCATAdminCalcHashFromFileHandle(file,&size,nullptr,0)||GetLastError()==ERROR_INSUFFICIENT_BUFFER){hash.resize(size);SetFilePointer(file,0,nullptr,FILE_BEGIN);if(!(strong?hash2(admin,file,&size,hash.data(),0):CryptCATAdminCalcHashFromFileHandle(file,&size,hash.data(),0)))hash.clear();}
  bool found=false;
  if(!hash.empty())if(HCATINFO info=CryptCATAdminEnumCatalogFromHash(admin,hash.data(),size,0,nullptr)){
   CATALOG_INFO details{};details.cbStruct=sizeof(details);
   if(CryptCATCatalogInfoFromContext(info,&details,0)){std::wstring tag;wchar_t hex[3];for(BYTE b:hash){swprintf_s(hex,L"%02X",b);tag+=hex;}
    WINTRUST_CATALOG_INFO member{};member.cbStruct=sizeof(member);member.pcwszCatalogFilePath=details.wszCatalogFile;member.pcwszMemberFilePath=path.c_str();member.hMemberFile=file;member.pcwszMemberTag=tag.c_str();member.pbCalculatedFileHash=hash.data();member.cbCalculatedFileHash=size;member.hCatAdmin=admin;
    Verify verify;verify.data.dwUnionChoice=WTD_CHOICE_CATALOG;verify.data.pCatalog=&member;verify.run();found=true;
    out.state=verify.status==ERROR_SUCCESS?verdicts::Signed::Signed:verdicts::Signed::Invalid;out.publisher=verify.publisher;}
   CryptCATAdminReleaseCatalogContext(admin,info,0);}
  CryptCATAdminReleaseContext(admin,0);if(found)return true;}
 return false;
}
}
std::wstring runtimeDigest(const std::wstring& path){
 HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
  FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
 if(file==INVALID_HANDLE_VALUE)return {};
 HCRYPTPROV provider=0;HCRYPTHASH hash=0;
 bool ok=bench_log::plainHandle(file,path)&&CryptAcquireContextW(&provider,nullptr,nullptr,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)
  &&CryptCreateHash(provider,CALG_SHA_256,0,0,&hash);
 BYTE block[65536];DWORD read=0;
 while(ok){
  if(!ReadFile(file,block,sizeof(block),&read,nullptr)){ok=false;break;}
  if(!read)break;
  ok=CryptHashData(hash,block,read,0)!=FALSE;
 }
 BYTE digest[32]{};DWORD size=sizeof(digest);
 if(ok)ok=CryptGetHashParam(hash,HP_HASHVAL,digest,&size,0)&&size==sizeof(digest);
 if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);CloseHandle(file);
 std::wstring hex;
 if(ok)for(const auto b:digest){hex+=L"0123456789abcdef"[b>>4];hex+=L"0123456789abcdef"[b&15];}
 return hex;
}
bool matchesRuntimeFile(const std::wstring& root,const std::wstring& path,const std::wstring& relative,const std::wstring& digest){
 return !root.empty()&&digest.size()==64&&_wcsicmp((root+L"\\"+relative).c_str(),path.c_str())==0&&runtimeDigest(path)==digest;
}
static std::wstring runningRuntime(){
 wchar_t local[32768]{},image[32768]{};
 const DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",local,_countof(local));
 const DWORD m=GetModuleFileNameW(nullptr,image,_countof(image));
 if(!n||n>=_countof(local)||!m||m>=_countof(image))return {};
 const auto prefix=std::wstring(local)+L"\\Fixmere\\Runtime-";
 const std::wstring path(image,m);
 if(path.size()<=prefix.size()||_wcsnicmp(path.c_str(),prefix.c_str(),prefix.size())!=0)return {};
 const auto end=path.find(L'\\',prefix.size());
 if(end==std::wstring::npos||end==prefix.size())return {};
 const auto root=path.substr(0,end);
 return bench_log::plainFolder(root)?root:std::wstring();
}
verdicts::Trust trust(const std::wstring& path){
 verdicts::Trust out;if(path.empty())return out;
 static const auto root=runningRuntime();
 if(!root.empty()&&path.size()>root.size()&&path[root.size()]==L'\\'&&_wcsnicmp(root.c_str(),path.c_str(),root.size())==0){
  const auto relative=path.substr(root.size()+1);
  const auto manifest=runtime_home::readStamp(root);
  const auto record=std::find_if(manifest.begin(),manifest.end(),[&](const auto& entry){return _wcsicmp(entry.first.c_str(),relative.c_str())==0;});
  if(record!=manifest.end()&&matchesRuntimeFile(root,path,record->first,record->second.digest))
   return {verdicts::Signed::Fixmere,L"Fixmere runtime"};
 }
 HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr);if(file==INVALID_HANDLE_VALUE)return out;
 WINTRUST_FILE_INFO info{};info.cbStruct=sizeof(info);info.pcwszFilePath=path.c_str();info.hFile=file;
 Verify embedded;embedded.data.dwUnionChoice=WTD_CHOICE_FILE;embedded.data.pFile=&info;embedded.run();
 if(embedded.status==ERROR_SUCCESS){out.state=verdicts::Signed::Signed;out.publisher=embedded.publisher;}
 else if(embedded.status==TRUST_E_NOSIGNATURE||embedded.status==TRUST_E_SUBJECT_FORM_UNKNOWN||embedded.status==TRUST_E_PROVIDER_UNKNOWN){if(!catalog(path,file,out))out.state=verdicts::Signed::Unsigned;}
 else out.state=verdicts::Signed::Invalid;
 CloseHandle(file);return out;
}
static std::wstring ownName(const std::wstring& path){
 DWORD unused=0;const DWORD size=GetFileVersionInfoSizeW(path.c_str(),&unused);if(!size)return {};
 std::vector<BYTE> data(size);if(!GetFileVersionInfoW(path.c_str(),0,size,data.data()))return {};
 struct Language {WORD language,page;};Language* languages=nullptr;UINT bytes=0;
 if(!VerQueryValueW(data.data(),L"\\VarFileInfo\\Translation",reinterpret_cast<void**>(&languages),&bytes)||bytes<sizeof(Language))return {};
 wchar_t key[64];swprintf_s(key,L"\\StringFileInfo\\%04x%04x\\FileDescription",languages->language,languages->page);
 const wchar_t* value=nullptr;UINT length=0;if(!VerQueryValueW(data.data(),key,reinterpret_cast<void**>(const_cast<wchar_t**>(&value)),&length)||!value)return {};
 return std::wstring(value,wcsnlen(value,length));
}
bool lostOnWhite(const std::vector<DWORD>& pixels){
 std::size_t seen=0,pale=0;for(const auto p:pixels)if((p>>24)>=64){++seen;if((std::min)({(p>>16)&255,(p>>8)&255,p&255})>=225)++pale;}
 return !seen||(seen<pixels.size()*9/10&&pale*20>=seen*19);
}
// The shell's logo has premultiplied colours; an icon needs them plain.
static HICON logoIcon(HBITMAP picture){
 BITMAP info{};if(!GetObjectW(picture,sizeof(info),&info)||info.bmWidth<=0||info.bmWidth>512||info.bmHeight<=0||info.bmHeight>512)return nullptr;
 BITMAPINFO format{};format.bmiHeader={sizeof(BITMAPINFOHEADER),info.bmWidth,-info.bmHeight,1,32,BI_RGB,0,0,0,0,0};
 std::vector<DWORD> pixels(static_cast<std::size_t>(info.bmWidth)*static_cast<std::size_t>(info.bmHeight));HICON out=nullptr;const HDC dc=GetDC(nullptr);if(!dc)return nullptr;
 if(GetDIBits(dc,picture,0,static_cast<UINT>(info.bmHeight),pixels.data(),&format,DIB_RGB_COLORS)==info.bmHeight){
  for(auto& p:pixels){const DWORD a=p>>24;if(!a||a==255)continue;const auto plain=[&](int shift){return (std::min)(255ul,((p>>shift)&255)*255/a)<<shift;};p=a<<24|plain(16)|plain(8)|plain(0);}
  if(lostOnWhite(pixels)){ReleaseDC(nullptr,dc);return nullptr;} /* the program's own icon is used instead */
  void* bits=nullptr;const HBITMAP colour=CreateDIBSection(dc,&format,DIB_RGB_COLORS,&bits,nullptr,0);
  const std::vector<BYTE> none(static_cast<std::size_t>((info.bmWidth+15)/16*2)*static_cast<std::size_t>(info.bmHeight));const HBITMAP mask=CreateBitmap(info.bmWidth,info.bmHeight,1,1,none.data());
  if(colour&&mask){memcpy(bits,pixels.data(),pixels.size()*sizeof(DWORD));ICONINFO icon{TRUE,0,0,mask,colour};out=CreateIconIndirect(&icon);}
  if(colour)DeleteObject(colour);if(mask)DeleteObject(mask);
 }
 ReleaseDC(nullptr,dc);return out;
}
// Helpers in one package have their own names. The Store name is for the app's main program (ChatGPT.exe) and for a file without a name of its own.
std::wstring storeOrOwn(const std::wstring& file,const std::wstring& store,const std::wstring& own){
 if(store.empty())return own;
 return own.empty()||!_wcsicmp(own.c_str(),file.c_str())||!_wcsicmp((store+L".exe").c_str(),file.c_str())?store:own;
}
AppLook appLook(const std::wstring& path,DWORD pid){
 AppLook out;if(path.empty())return out;std::wstring store;
 const auto low=verdicts::lower(path);
 /* only programs inside a package folder: a shared host such as WWAHost.exe runs many apps from one path */
 if(low.find(L"\\windowsapps\\")!=std::wstring::npos||low.find(L"\\systemapps\\")!=std::wstring::npos){
  std::wstring app;if(const HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid)){
   std::wstring now(32768,L'\0');DWORD length=32768;wchar_t id[256]{};UINT32 count=256;
   if(QueryFullProcessImageNameW(process,0,now.data(),&length)&&!_wcsicmp(now.c_str(),path.c_str())&&GetApplicationUserModelId(process,&count,id)==ERROR_SUCCESS)app=id; /* the number may belong to another program by now */
   CloseHandle(process);}
  const HRESULT com=app.empty()?E_FAIL:CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
  if(!app.empty()&&(SUCCEEDED(com)||com==RPC_E_CHANGED_MODE)){
   IShellItem* item=nullptr;if(SUCCEEDED(SHCreateItemFromParsingName((L"shell:AppsFolder\\"+app).c_str(),nullptr,IID_PPV_ARGS(&item)))){
    PWSTR name=nullptr;if(SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY,&name))){store=name;out.store=true;CoTaskMemFree(name);}
    IShellItemImageFactory* images=nullptr;if(SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&images)))){HBITMAP picture=nullptr;
     if(SUCCEEDED(images->GetImage(SIZE{64,64},SIIGBF_ICONONLY,&picture))){if(const HICON icon=logoIcon(picture))out.icon.reset(icon,[](HICON h){DestroyIcon(h);});DeleteObject(picture);}
     images->Release();}
    item->Release();}
   if(SUCCEEDED(com))CoUninitialize();}
 }
 out.name=storeOrOwn(path.substr(path.find_last_of(L'\\')+1),store,ownName(path));
 return out;
}
}
