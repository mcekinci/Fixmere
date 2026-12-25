#pragma once
// Fixmere Disk > Partitions: reads the disks of this PC into the planning model. Nothing here writes.
#include "disk_inventory_native.hpp"
#include "partition_core.hpp"
#include <map>

namespace partition {
struct Drive {unsigned number=0;std::wstring model,serial,bus,identity,layout;Model now;}; /* identity and layout: compared again before every write */

namespace disk {
using physical::Handle;using physical::ctl;
using Place=std::pair<DWORD,std::uint64_t>; /* disk number and byte offset */
// Where a volume starts. Volumes over several disks have no single place.
inline bool placeOf(const std::wstring& device,Place& out){
 Handle h(CreateFileW(device.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr));VOLUME_DISK_EXTENTS e{};DWORD got=0;
 if(!h.valid()||!ctl(h.h,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,nullptr,0,&e,sizeof(e),got)||e.NumberOfDiskExtents!=1)return false;
 out={e.Extents[0].DiskNumber,static_cast<std::uint64_t>(e.Extents[0].StartingOffset.QuadPart)};return true;
}
inline std::vector<std::wstring> registry(const wchar_t* key,const wchar_t* value){
 std::vector<wchar_t> data(16384);DWORD bytes=static_cast<DWORD>((data.size()-2)*sizeof(wchar_t));std::vector<std::wstring> out;
 if(RegGetValueW(HKEY_LOCAL_MACHINE,key,value,RRF_RT_REG_SZ|RRF_RT_REG_MULTI_SZ,nullptr,data.data(),&bytes)!=ERROR_SUCCESS)return out;
 for(const wchar_t* p=data.data();*p;p+=wcslen(p)+1)out.push_back(p);
 return out;
}
inline std::wstring windowsVolume(){wchar_t windows[MAX_PATH]{};return GetWindowsDirectoryW(windows,MAX_PATH)?std::wstring(L"\\\\.\\")+windows[0]+L":":std::wstring();}
// Fixmere PE runs from memory: there, no disk holds the running Windows.
inline bool runsFromMemory(){
 HKEY k{};if(RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\MiniNT",0,KEY_READ,&k)!=ERROR_SUCCESS)return false;
 RegCloseKey(k);Place place;return !placeOf(windowsVolume(),place);
}
struct Volumes {std::set<Place> running,starts,pageFiles,locked,holds;std::map<Place,std::uint64_t> size;};
inline Volumes volumes(){
 Volumes v;Place at;if(placeOf(windowsVolume(),at))v.running.insert(at);
 for(const auto& path:registry(L"SYSTEM\\Setup",L"SystemPartition"))if(placeOf(L"\\\\?\\GLOBALROOT"+path,at))v.starts.insert(at);
 for(const auto& path:registry(L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management",L"ExistingPageFiles"))
  if(path.size()>6&&path.compare(0,4,L"\\??\\")==0&&path[5]==L':'&&placeOf(std::wstring(L"\\\\.\\")+path[4]+L":",at))v.pageFiles.insert(at);
 wchar_t name[MAX_PATH]{};const HANDLE search=FindFirstVolumeW(name,MAX_PATH);if(search==INVALID_HANDLE_VALUE)return v;
 do{
  std::wstring device=name;if(!device.empty()&&device.back()==L'\\')device.pop_back();
  if(!placeOf(device,at))continue;
  wchar_t fs[32]{};if(!GetVolumeInformationW(name,nullptr,0,nullptr,nullptr,nullptr,fs,32)){if(GetLastError()==DWORD(0x80310000))v.locked.insert(at); /* FVE_E_LOCKED_VOLUME */continue;}
  if(GetFileAttributesW((std::wstring(name)+L"Windows\\System32\\ntoskrnl.exe").c_str())!=INVALID_FILE_ATTRIBUTES)v.holds.insert(at);
  if(wcscmp(fs,L"NTFS"))continue;
  Handle h(CreateFileW(device.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr));NTFS_VOLUME_DATA_BUFFER n{};DWORD got=0;
  if(h.valid()&&ctl(h.h,FSCTL_GET_NTFS_VOLUME_DATA,nullptr,0,&n,sizeof(n),got))v.size[at]=static_cast<std::uint64_t>(n.NumberSectors.QuadPart)*n.BytesPerSector;
 }while(FindNextVolumeW(search,name,MAX_PATH));
 FindVolumeClose(search);return v;
}
// What the inventory calls "Other", told apart: only the type says that a disk is dynamic, in Storage Spaces, or has an extended partition.
inline void special(const std::wstring& path,Model& m,std::set<std::uint64_t>& containers){
 Handle h(physical::openInventoryReadOnly(path,CreateFileW));std::vector<BYTE> data(1024*1024);DWORD got=0;
 if(!h.valid()||!ctl(h.h,IOCTL_DISK_GET_DRIVE_LAYOUT_EX,nullptr,0,data.data(),static_cast<DWORD>(data.size()),got)){m.blocked=L"Windows cannot read this disk's partitions.";return;}
 static constexpr GUID ldmMeta={0x5808c8aa,0x7e8f,0x42e0,{0x85,0xd2,0xe1,0xe9,0x04,0x34,0xcf,0xb3}},ldmData={0xaf9b60a0,0x1431,0x4f62,{0xbc,0x68,0x33,0x11,0x71,0x4a,0x69,0xad}},spaces={0xe75caf8f,0xf680,0x4cee,{0xaf,0xa3,0xb0,0x01,0xe5,0x6e,0xfc,0x2d}};
 const wchar_t* dynamic=L"This is a dynamic disk. Fixmere does not change those.";
 const auto* l=reinterpret_cast<const DRIVE_LAYOUT_INFORMATION_EX*>(data.data());
 for(DWORD i=0;i<l->PartitionCount;++i){
  const auto& p=l->PartitionEntry[i];if(!p.PartitionLength.QuadPart)continue;
  if(p.PartitionStyle==PARTITION_STYLE_GPT){
   if(p.Gpt.PartitionType==ldmMeta||p.Gpt.PartitionType==ldmData)m.blocked=dynamic;
   if(p.Gpt.PartitionType==spaces)m.blocked=L"This disk belongs to Storage Spaces. Fixmere does not change those.";
  }else if(p.PartitionStyle==PARTITION_STYLE_MBR){
   if(p.Mbr.PartitionType==0x42)m.blocked=dynamic;
   if(p.Mbr.PartitionType==0x05||p.Mbr.PartitionType==0x0f||p.Mbr.PartitionType==0x85){m.extended=true;containers.insert(static_cast<std::uint64_t>(p.StartingOffset.QuadPart));}
  }
 }
}
inline Drive drive(const physical::Disk& d,const Volumes& v,bool memory){
 Drive out;out.number=d.state.number;out.model=d.model;out.serial=d.serial;out.bus=d.bus;out.identity=physical::wide(d.state.identity);out.layout=physical::wide(d.state.layoutIdentity);
 auto& m=out.now;m.bytes=d.state.bytes;m.logical=d.state.logical?d.state.logical:512;m.style=d.state.layout=="GPT"?Style::Gpt:d.state.layout=="MBR"?Style::Mbr:Style::Raw;
 m.readOnly=d.state.readOnly;m.offline=d.state.offline;m.running=d.state.running&&!memory;
 if(!d.osKnown&&!memory)m.blocked=d.issue.empty()?L"Fixmere cannot tell whether Windows runs from this disk.":d.issue;
 std::set<std::uint64_t> containers;if(m.blocked.empty())special(d.path,m,containers);
 if(m.blocked.empty()&&d.state.identity.empty())m.blocked=L"This disk has no serial number or other identity, so Fixmere cannot be sure to change the right one.";
 for(const auto& p:d.parts){
  if(p.kind==L"Other"&&containers.count(p.start))continue;
  const Place at{d.state.number,p.start};Block b;b.start=p.start;b.length=p.length;b.used=p.used;b.label=p.label;b.fs=p.fs;b.letter=p.letter.empty()?wchar_t(0):p.letter[0];
  b.kind=p.kind==L"EFI"?Kind::Efi:p.kind==L"MSR"?Kind::Msr:p.kind==L"Recovery"?Kind::Recovery:p.kind==L"Data"||p.kind==L"NTFS"||p.kind==L"FAT32"||p.kind==L"FAT"?Kind::Data:Kind::Other;
  b.windows=v.running.count(at)!=0;b.startsPc=v.starts.count(at)!=0||(v.starts.empty()&&!memory&&b.kind==Kind::Efi); /* Windows did not say which one it starts from: protect them all */ b.pageFile=v.pageFiles.count(at)!=0;b.locked=v.locked.count(at)!=0;b.holdsWindows=!b.windows&&v.holds.count(at)!=0;
  const auto size=v.size.find(at);if(size!=v.size.end())b.fsLength=size->second;
  m.running=m.running||b.windows||b.startsPc||b.pageFile;m.parts.push_back(b);
 }
 return out;
}
}
inline std::vector<Drive> readDrives(){
 const auto found=physical::inventory();const auto v=disk::volumes();const bool memory=disk::runsFromMemory();
 std::vector<Drive> out;for(const auto& d:found)if(d.state.number!=MAXDWORD)out.push_back(disk::drive(d,v,memory));
 std::sort(out.begin(),out.end(),[](const Drive& a,const Drive& b){return a.number<b.number;});return out;
}
}
