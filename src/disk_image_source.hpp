#pragma once
#include <windows.h>
#include <winioctl.h>
#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <vector>

namespace physical {
enum class ImageDiskConflict {None,OnDestination,Unknown};
inline ImageDiskConflict imageDiskConflict(const std::vector<DWORD>& disks,DWORD destination){
 if(std::find(disks.begin(),disks.end(),destination)!=disks.end())return ImageDiskConflict::OnDestination;
 return disks.empty()?ImageDiskConflict::Unknown:ImageDiskConflict::None;
}
template<class Extents>
inline ImageDiskConflict imageDiskConflict(const std::vector<HANDLE>& parts,DWORD destination,Extents extents){
 bool unknown=parts.empty();
 for(const auto part:parts){
  const auto result=imageDiskConflict(extents(part),destination);
  if(result==ImageDiskConflict::OnDestination)return result;
  unknown|=result==ImageDiskConflict::Unknown;
 }
 return unknown?ImageDiskConflict::Unknown:ImageDiskConflict::None;
}
// Resolve through the open file so mount points, drive aliases and reparse points name the volume actually read.
inline std::vector<DWORD> imageFileDisks(HANDLE file){
 wchar_t name[32768]{};
 const auto size=GetFinalPathNameByHandleW(file,name,DWORD(std::size(name)),VOLUME_NAME_GUID|FILE_NAME_NORMALIZED);
 if(!size||size>=std::size(name))return {};
 std::wstring volume(name,size);
 if(volume.rfind(LR"(\\?\Volume{)",0)!=0)return {};
 const auto end=volume.find(L'}');
 if(end==volume.npos||end+1>=volume.size()||volume[end+1]!=L'\\')return {};
 volume.resize(end+1);
 std::vector<BYTE> buffer(65536);
 const HANDLE handle=CreateFileW(volume.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
 if(handle==INVALID_HANDLE_VALUE)return {};
 DWORD got=0;
 const BOOL ok=DeviceIoControl(handle,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,nullptr,0,buffer.data(),DWORD(buffer.size()),&got,nullptr);
 CloseHandle(handle);
 constexpr size_t start=offsetof(VOLUME_DISK_EXTENTS,Extents);
 if(!ok||got<start||got>buffer.size())return {};
 const auto& result=*reinterpret_cast<const VOLUME_DISK_EXTENTS*>(buffer.data());
 if(result.NumberOfDiskExtents>(got-start)/sizeof(DISK_EXTENT))return {};
 std::vector<DWORD> disks;
 for(DWORD i=0;i<result.NumberOfDiskExtents;++i)disks.push_back(result.Extents[i].DiskNumber);
 return disks;
}
inline const char* imageDiskWarning(ImageDiskConflict conflict){
 if(conflict==ImageDiskConflict::OnDestination)return "This disk holds the image you are restoring.";
 if(conflict==ImageDiskConflict::Unknown)return "Fixmere Disk could not verify which physical disk holds the image. Choose an image on a separate local disk.";
 return "";
}
}
