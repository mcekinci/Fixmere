#pragma once
// Fixmere Disk > Partitions: carries out a reviewed plan, one step at a time, with Windows' own Virtual Disk Service.
// run() holds the safety rules and knows no Windows calls, so tests cover it with a made-up disk. windows() does one step for real.
#include "partition_disk.hpp"
#include <initguid.h>
#include <vds.h>
#include <functional>
#pragma comment(lib,"ole32.lib")

namespace partition {
struct Outcome {std::size_t done=0;std::wstring error;bool stopped=false;bool ok()const{return error.empty()&&!stopped;}};
struct Engine {
 std::function<std::vector<Drive>()> read;
 std::function<std::wstring(const Drive&,const Step&)> act; /* empty text: done */
 std::function<bool(std::size_t)> before;                   /* called before each step; false stops there */
};
inline const Drive* sameDrive(const std::vector<Drive>& all,const Drive& d){for(const auto& x:all)if(x.number==d.number&&x.identity==d.identity&&x.now.bytes==d.now.bytes)return &x;return nullptr;}
// Did the disk end up as planned? Windows may round a size by up to a cylinder on old MBR disks, so 8 MB apart is still the same.
inline bool matches(const Model& want,const Model& got){
 const auto near8=[](std::uint64_t a,std::uint64_t b){return (a>b?a-b:b-a)<=8*MiB;};
 const auto count=[](const Model& m){return std::count_if(m.parts.begin(),m.parts.end(),[](const Block& b){return b.kind!=Kind::Msr;});}; /* whether Windows adds its reserve depends on the kind of disk */
 if(want.style==Style::Raw)return emptyDisk(got);
 if(want.style!=got.style||count(want)!=count(got))return false;
 for(const auto& w:want.parts){if(w.kind==Kind::Msr)continue;const auto g=std::find_if(got.parts.begin(),got.parts.end(),[&](const Block& b){return w.kind==b.kind&&near8(w.start,b.start);});if(g==got.parts.end()||!near8(w.length,g->length)||(w.kind==Kind::Data&&(w.fs!=g->fs||w.letter!=g->letter)))return false;}
 return true;
}
// The disk is read again before every step and compared with what was reviewed, then with what the step before it should have left.
inline Outcome run(const Drive& reviewed,const std::vector<Step>& steps,const Engine& engine){
 Outcome out;const auto stop=[&](std::wstring why){out.error=std::move(why);return out;};
 try{
  auto all=engine.read();const auto* now=sameDrive(all,reviewed);
  if(!now)return stop(L"The disk is no longer connected, or another disk took its place. Nothing was changed.");
  if(now->layout!=reviewed.layout)return stop(L"The disk changed after you reviewed the plan. Nothing was changed. Refresh and plan again.");
  const auto plan=replay(now->now,steps);if(!plan.ok())return stop(L"Step "+std::to_wstring(plan.bad+1)+L" no longer fits: "+plan.why+L" Nothing was changed.");
  for(std::size_t i=0;i<steps.size();++i){
   if(engine.before&&!engine.before(i)){out.stopped=true;return out;}
   auto s=steps[i];const auto why=refuse(now->now,s);if(!why.empty())return stop(why);
   const auto want=after(now->now,s);const auto failed=engine.act(*now,s);if(!failed.empty())return stop(failed);
   const Drive was=*now;all=engine.read();now=sameDrive(all,was);if(!now)return stop(L"The disk disappeared during this step. Check its cable, then refresh to see what is on it.");
   if(!matches(want,now->now))return stop(L"Windows reported success, but the disk does not look as planned. Refresh and check it before you go on.");
   ++out.done;
  }
 }catch(const std::exception&){return stop(L"The disk could not be read again, so Fixmere stopped.");}
 return out;
}

namespace vds {
template<class T> struct P {
 T* p=nullptr;P()=default;P(const P&)=delete;P& operator=(const P&)=delete;P(P&& o)noexcept:p(o.p){o.p=nullptr;}P& operator=(P&& o)noexcept{std::swap(p,o.p);return *this;}~P(){if(p)p->Release();}
 T** put(){if(p)p->Release();p=nullptr;return &p;}T* operator->()const{return p;}explicit operator bool()const{return p!=nullptr;}
 template<class U> HRESULT as(P<U>& out)const{return p?p->QueryInterface(__uuidof(U),reinterpret_cast<void**>(out.put())):E_POINTER;}
};
struct Com {HRESULT h=CoInitializeEx(nullptr,COINIT_MULTITHREADED);~Com(){if(SUCCEEDED(h))CoUninitialize();}};
template<class F> void each(IEnumVdsObject* e,F f){if(e)for(;;){P<IUnknown> u;ULONG n=0;if(e->Next(1,u.put(),&n)!=S_OK||!n)return;f(u);}}
inline HRESULT wait(HRESULT h,const P<IVdsAsync>& a){if(FAILED(h))return h;if(!a)return E_POINTER;HRESULT result=S_OK;VDS_ASYNC_OUTPUT o{};h=a->Wait(&result,&o);return FAILED(h)?h:result;}
inline std::wstring failure(HRESULT h,const wchar_t* what){
 wchar_t code[16]{};swprintf_s(code,L"0x%08lX",static_cast<unsigned long>(h));
 const std::wstring why=h==E_ACCESSDENIED||h==HRESULT(VDS_E_ACCESS_DENIED)?L" A program may be using it.":h==HRESULT(VDS_E_DEVICE_IN_USE)||h==HRESULT(VDS_E_VOLUME_NOT_MOUNTED)?L" Something is using it. Close programs and folders that are open on it.":h==HRESULT(VDS_E_NOT_ENOUGH_SPACE)?L" Windows found too little free space.":L"";
 return std::wstring(L"Windows could not ")+what+L" ("+code+L")."+why;
}
struct Service {
 P<IVdsServiceLoader> loader;P<IVdsService> svc;
 HRESULT open(){auto h=CoCreateInstance(CLSID_VdsLoader,nullptr,CLSCTX_LOCAL_SERVER,__uuidof(IVdsServiceLoader),reinterpret_cast<void**>(loader.put()));if(SUCCEEDED(h))h=loader->LoadService(nullptr,svc.put());if(SUCCEEDED(h))h=svc->WaitForServiceReady();if(SUCCEEDED(h)){svc->Reenumerate();svc->Refresh();}return h;}
 bool disk(unsigned number,P<IVdsDisk>& out,VDS_DISK_PROP& prop){
  const auto want=L"\\\\?\\PhysicalDrive"+std::to_wstring(number);
  const auto look=[&](const P<IUnknown>& u){P<IVdsDisk> d;if(out||FAILED(u.as(d)))return;VDS_DISK_PROP p{};if(FAILED(d->GetProperties(&p)))return;const bool hit=p.pwszName&&!_wcsicmp(p.pwszName,want.c_str());for(void* s:{p.pwszDiskAddress,p.pwszName,p.pwszFriendlyName,p.pwszAdaptorName,p.pwszDevicePath})CoTaskMemFree(s);if(hit){prop=p;out=std::move(d);}};
  P<IEnumVdsObject> e;svc->QueryProviders(VDS_QUERY_SOFTWARE_PROVIDERS,e.put());
  each(e.p,[&](const P<IUnknown>& u){P<IVdsSwProvider> s;if(FAILED(u.as(s)))return;P<IEnumVdsObject> packs;s->QueryPacks(packs.put());each(packs.p,[&](const P<IUnknown>& q){P<IVdsPack> pack;if(FAILED(q.as(pack)))return;P<IEnumVdsObject> disks;pack->QueryDisks(disks.put());each(disks.p,look);});});
  P<IEnumVdsObject> raw;svc->QueryUnallocatedDisks(raw.put());each(raw.p,look);return static_cast<bool>(out);
 }
 bool basic(P<IVdsSwProvider>& out){P<IEnumVdsObject> e;svc->QueryProviders(VDS_QUERY_SOFTWARE_PROVIDERS,e.put());each(e.p,[&](const P<IUnknown>& u){P<IVdsProvider> v;if(out||FAILED(u.as(v)))return;VDS_PROVIDER_PROP p{};if(FAILED(v->GetProperties(&p)))return;CoTaskMemFree(p.pwszName);CoTaskMemFree(p.pwszVersion);if(!(p.ulFlags&VDS_PF_DYNAMIC))u.as(out);});return static_cast<bool>(out);}
 template<class T> HRESULT object(const VDS_OBJECT_ID& id,VDS_OBJECT_TYPE type,P<T>& out){P<IUnknown> u;const auto h=svc->GetObject(id,type,u.put());return FAILED(h)?h:u.as(out);}
 // The volume that starts at this byte. A new one takes a moment to appear.
 bool volume(const VDS_OBJECT_ID& id,std::uint64_t start,P<IVdsVolume>& out){
  for(int i=0;i<60&&!out;++i){P<IVdsDisk> d;VDS_DISK_EXTENT* e=nullptr;LONG n=0;if(SUCCEEDED(object(id,VDS_OT_DISK,d))&&SUCCEEDED(d->QueryExtents(&e,&n))){for(LONG j=0;j<n&&!out;++j)if(e[j].ullOffset==start&&e[j].volumeId.Data1)object(e[j].volumeId,VDS_OT_VOLUME,out);CoTaskMemFree(e);}if(!out){Sleep(250);if(i%8==7){svc->Reenumerate();svc->Refresh();}}}
  return static_cast<bool>(out);
 }
};
// "\\?\Volume{...}\" of the volume at this place, or empty.
inline std::wstring volumeName(const disk::Place& at,int tries=1){
 for(int i=0;i<tries;++i){
  if(i)Sleep(250);
  wchar_t name[MAX_PATH]{};const HANDLE search=FindFirstVolumeW(name,MAX_PATH);if(search==INVALID_HANDLE_VALUE)continue;
  std::wstring found;do{std::wstring device=name;if(!device.empty()&&device.back()==L'\\')device.pop_back();disk::Place p;if(disk::placeOf(device,p)&&p==at)found=name;}while(found.empty()&&FindNextVolumeW(search,name,MAX_PATH));
  FindVolumeClose(search);if(!found.empty())return found;
 }
 return {};
}
// Whether the volume can be locked right now: not when a program has a file open on it. Nothing stays locked.
inline bool inUse(const disk::Place& at){
 auto name=volumeName(at);if(name.empty())return false;
 name.pop_back();for(int i=0;i<6;++i){if(i)Sleep(300);physical::Handle h(CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr));DWORD got=0;if(h.valid()&&physical::ctl(h.h,FSCTL_LOCK_VOLUME,nullptr,0,nullptr,0,got)){physical::ctl(h.h,FSCTL_UNLOCK_VOLUME,nullptr,0,nullptr,0,got);return false;}}
 return true;
}
inline std::wstring busy(const Block& b){return name(b)+L" is in use. Close programs and folders that are open on it, then try again.";}
inline std::wstring taken(wchar_t letter){return letter&&(GetLogicalDrives()&(1u<<(letter-L'A')))?std::wstring(L"The letter ")+letter+L": is in use.":std::wstring();}
// A removable disk keeps its letter while it has no partitions, and the next partition gets it back.
inline bool keptLetter(unsigned number,wchar_t letter){
 if(!letter)return false;
 const wchar_t device[]={L'\\',L'\\',L'.',L'\\',letter,L':',0};physical::Handle h(CreateFileW(device,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr));
 STORAGE_DEVICE_NUMBER n{};DWORD got=0;return h.valid()&&physical::ctl(h.h,IOCTL_STORAGE_GET_DEVICE_NUMBER,nullptr,0,&n,sizeof(n),got)&&got>=sizeof(n)&&n.DeviceType==FILE_DEVICE_DISK&&n.DeviceNumber==number;
}
inline std::wstring setLetter(const disk::Place& at,wchar_t old,wchar_t next){
 if(old){const wchar_t root[]={old,L':',L'\\',0};disk::Place p;const wchar_t device[]={L'\\',L'\\',L'.',L'\\',old,L':',0};if(!disk::placeOf(device,p)||p!=at)return std::wstring(L"The letter ")+old+L": now belongs to something else.";if(!DeleteVolumeMountPointW(root))return failure(HRESULT_FROM_WIN32(GetLastError()),L"remove the drive letter");}
 if(!next)return {};
 if(const auto why=taken(next);!why.empty())return why;
 const auto volume=volumeName(at,20);const wchar_t root[]={next,L':',L'\\',0};
 return volume.empty()?std::wstring(L"Windows did not show the partition in time."):SetVolumeMountPointW(root,volume.c_str())?std::wstring():failure(HRESULT_FROM_WIN32(GetLastError()),L"give it the drive letter");
}
inline wchar_t letterOf(const std::wstring& volume){std::vector<wchar_t> paths(4096);DWORD n=0;if(GetVolumePathNamesForVolumeNameW(volume.c_str(),paths.data(),static_cast<DWORD>(paths.size()),&n))for(const wchar_t* p=paths.data();*p;p+=wcslen(p)+1)if(wcslen(p)==3&&p[1]==L':')return p[0];return 0;}
}
// One step for real. d was read a moment ago and refuse() allowed the step.
inline std::wstring windows(const Drive& d,const Step& s){
 using namespace vds;const Com com;
 // Holding the disk open keeps its number from going to another disk during the step.
 physical::Handle hold(physical::openInventoryReadOnly(physical::diskPath(d.number),CreateFileW));if(!hold.valid())return L"The disk could not be opened. It may have been unplugged.";
 const auto same=physical::inspect(hold.h,physical::diskPath(d.number),true,true);if(physical::wide(same.state.identity)!=d.identity||physical::wide(same.state.layoutIdentity)!=d.layout)return L"The disk changed a moment ago. Refresh and plan again.";
 const auto* p=partAt(d.now,s.start);const disk::Place at{d.number,s.start};
 if(s.what==Do::Label){const auto volume=volumeName(at);return volume.empty()?L"Windows does not show this partition.":SetVolumeLabelW(volume.c_str(),s.label.c_str())?L"":failure(HRESULT_FROM_WIN32(GetLastError()),L"change the name");}
 if(s.what==Do::Letter||(s.what==Do::Create&&!(d.now.parts.empty()&&keptLetter(d.number,s.letter))))if(const auto why=taken(s.letter);!why.empty())return why; /* before anything is removed or made */
 if(s.what==Do::Letter)return inUse(at)?busy(*p):setLetter(at,p->letter,s.letter);
 if((s.what==Do::Delete||s.what==Do::Format)&&inUse(at))return busy(*p);
 if(s.what==Do::Clean)for(const auto& b:d.now.parts)if(inUse({d.number,b.start}))return busy(b);
 Service service;auto h=service.open();if(FAILED(h))return failure(h,L"start its disk service");
 P<IVdsDisk> disk;VDS_DISK_PROP prop{};if(!service.disk(d.number,disk,prop))return L"Windows' disk service does not list this disk.";
 P<IVdsAdvancedDisk> advanced;P<IVdsAsync> job;
 if(s.what==Do::Initialise){
  if(d.now.style==s.style)return {}; /* the empty table Windows made itself */
  const auto style=s.style==Style::Mbr?VDS_PST_MBR:VDS_PST_GPT;P<IVdsPack> pack;
  if(SUCCEEDED(disk->GetPack(pack.put()))&&pack){h=disk->ConvertStyle(style);return FAILED(h)?failure(h,L"set up the disk"):L"";} /* removable disks already belong to a pack */
  P<IVdsSwProvider> provider;if(!service.basic(provider))return L"Windows' disk service has no provider for basic disks.";
  h=provider->CreatePack(pack.put());if(SUCCEEDED(h))h=pack->AddDisk(prop.id,style,FALSE);return FAILED(h)?failure(h,L"set up the disk"):L"";
 }
 h=disk.as(advanced);if(FAILED(h))return failure(h,L"open the disk for changes");
 if(s.what==Do::Clean){
  h=wait(advanced->Clean(TRUE,TRUE,FALSE,job.put()),job);
  /* On a USB stick Windows removes the partitions, mounts what is left and then refuses its own next write. The second time it is done. */
  if(h==E_ACCESSDENIED||h==HRESULT(VDS_E_ACCESS_DENIED)){Sleep(1000);service.svc->Refresh();h=wait(advanced->Clean(TRUE,TRUE,FALSE,job.put()),job);}
  return FAILED(h)?failure(h,L"clean the disk"):L"";
 }
 if(s.what==Do::Delete){h=advanced->DeletePartition(s.start,FALSE,p->kind!=Kind::Data);return FAILED(h)?failure(h,L"delete the partition"):L"";}
 if(s.what==Do::Create){
  CREATE_PARTITION_PARAMETERS q{};if(d.now.style==Style::Gpt){q.style=VDS_PST_GPT;q.GptPartInfo.partitionType={0xebd0a0a2,0xb9e5,0x4433,{0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7}};if(FAILED(CoCreateGuid(&q.GptPartInfo.partitionId)))return L"Windows could not make an identity for the partition.";wcscpy_s(q.GptPartInfo.name,L"Basic data partition");}else{q.style=VDS_PST_MBR;q.MbrPartInfo.partitionType=s.fs==L"FAT32"?BYTE(0x0c):BYTE(0x07);}
  h=wait(advanced->CreatePartition(s.start,s.bytes,&q,job.put()),job);if(FAILED(h))return failure(h,L"make the partition");
 }
 P<IVdsVolume> volume;const auto made=[&](std::wstring why){return s.what==Do::Create?std::move(why)+L" The new partition was made, but it is not ready. Format or delete it.":std::move(why);};
 if(!service.volume(prop.id,s.start,volume))return made(L"Windows did not show the partition in time.");
 if(s.what==Do::Create||s.what==Do::Format){
  P<IVdsVolumeMF2> format;h=volume.as(format);auto type=s.fs,label=s.label;if(SUCCEEDED(h))h=wait(format->FormatEx(type.data(),0,0,label.data(),FALSE,TRUE,FALSE,job.put()),job);if(FAILED(h))return made(failure(h,L"format it"));
  if(s.what==Do::Format)return {};
  const auto root=volumeName(at,20);if(root.empty())return L"Windows did not show the new partition in time.";
  const auto given=letterOf(root);if(given==s.letter)return {}; /* Windows may have given it a letter by itself */
  const auto why=setLetter(at,given,s.letter);return why.empty()?why:why+L" The new partition was made and formatted.";
 }
 if(s.what==Do::Shrink){P<IVdsVolumeShrink> shrink;h=volume.as(shrink);if(SUCCEEDED(h))h=wait(shrink->Shrink(s.bytes,s.bytes,job.put()),job);return FAILED(h)?failure(h,L"shrink it"):L"";}
 VDS_INPUT_DISK more{};more.diskId=prop.id;more.ullSize=s.bytes;h=wait(volume->Extend(&more,1,job.put()),job);return FAILED(h)?failure(h,L"grow it"):L"";
}
// How many bytes Windows can free at the end of an NTFS partition; UINT64_MAX when it does not say.
inline std::uint64_t reclaimable(const Drive& d,std::uint64_t start){
 using namespace vds;const Com com;Service service;P<IVdsDisk> disk;VDS_DISK_PROP prop{};P<IVdsVolume> volume;P<IVdsVolumeShrink> shrink;ULONGLONG bytes=0;
 return SUCCEEDED(service.open())&&service.disk(d.number,disk,prop)&&service.volume(prop.id,start,volume)&&SUCCEEDED(volume.as(shrink))&&SUCCEEDED(shrink->QueryMaxReclaimableBytes(&bytes))?bytes:UINT64_MAX;
}
// The disk before the change, as text. A record to look things up in, not an undo.
inline std::wstring record(const Drive& d,const std::vector<Step>& steps){
 std::wstring out=L"Disk "+std::to_wstring(d.number)+L", "+d.model+L", serial "+d.serial+L", "+std::to_wstring(d.now.bytes)+L" bytes, "+(d.now.style==Style::Gpt?L"GPT":d.now.style==Style::Mbr?L"MBR":L"not set up")+L"\r\n\r\nPartitions before the change (start and length in bytes):\r\n";
 for(const auto& b:d.now.parts)out+=L"  "+name(b)+L", "+(b.fs.empty()?L"no file system":b.fs)+L", start "+std::to_wstring(b.start)+L", length "+std::to_wstring(b.length)+L", used "+std::to_wstring(b.used)+L"\r\n";
 out+=L"\r\nPlanned changes:\r\n";auto m=d.now;for(std::size_t i=0;i<steps.size();++i){out+=L"  "+std::to_wstring(i+1)+L". "+describe(m,steps[i])+L"\r\n";m=after(m,steps[i]);}
 return out+L"\r\nThis is a record of the old layout. It cannot bring deleted files back.\r\n";
}
}
