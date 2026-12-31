#pragma once
#include <windows.h>
#include <filesystem>
#include <memory>
#include <utility>
#include <atomic>
#include <fstream>
#include <map>
#include "network_windows.hpp"
#include <string>
#include <stdexcept>
#ifdef NETWORK_RESCUE_TEST
#include <functional>
#endif
namespace driver_import {
namespace fs=std::filesystem;
using net_windows::ioPath;
using net_windows::plainPath;
struct PathTooLong {};
struct ImportSpace {std::wstring drive;};
struct ImportBusy {};
inline fs::path absolutePath(const fs::path& path){
 const auto plain=plainPath(path);
 return (plain.is_absolute()?plain:fs::absolute(plain)).lexically_normal();
}
inline bool Within(const fs::path& child,const fs::path& parent){
 auto a=child.lexically_normal(),b=parent.lexically_normal();auto x=a.begin(),y=b.begin();
 for(;y!=b.end();++x,++y)if(x==a.end()||CompareStringOrdinal(x->c_str(),-1,y->c_str(),-1,TRUE)!=CSTR_EQUAL)return false;return true;
}
inline bool Separate(const fs::path& source,const fs::path& root){return !Within(source,root)&&!Within(root,source);}
inline void NoReparse(const fs::path& path){fs::path part;for(const auto& name:plainPath(path)){part/=name;if(part==part.root_name())continue;DWORD a=GetFileAttributesW(ioPath(part).c_str());if(a==INVALID_FILE_ATTRIBUTES || a&FILE_ATTRIBUTE_REPARSE_POINT)throw std::runtime_error("unavailable/reparse path");}}
template<class AfterCopy> inline void CopyPackage(const fs::path& source,const fs::path& stage,std::atomic<bool>& cancel,AfterCopy afterCopy,bool forSetup=false){
 for(const auto& entry:fs::recursive_directory_iterator(ioPath(source))){
  const auto file=plainPath(entry.path());
  if(cancel.load())throw std::runtime_error("import cancelled");NoReparse(file);if(!entry.is_regular_file())continue;
  const auto dest=stage/file.lexically_relative(source);
  if(forSetup&&!net_windows::setupPath(dest))throw PathTooLong{};
  fs::create_directories(ioPath(dest.parent_path()));
  BOOL cancelled=FALSE;auto progress=[](LARGE_INTEGER,LARGE_INTEGER,LARGE_INTEGER,LARGE_INTEGER,DWORD,DWORD,HANDLE,HANDLE,LPVOID context)->DWORD{return static_cast<std::atomic<bool>*>(context)->load()?PROGRESS_CANCEL:PROGRESS_CONTINUE;};
  if(!CopyFileExW(ioPath(file).c_str(),ioPath(dest).c_str(),progress,&cancel,&cancelled,COPY_FILE_FAIL_IF_EXISTS|COPY_FILE_COPY_SYMLINK)){
   const DWORD error=GetLastError();
   if(error==ERROR_DISK_FULL||error==ERROR_HANDLE_DISK_FULL)throw ImportSpace{stage.root_path().wstring()};
   throw std::runtime_error("package copy failed");
  }
  NoReparse(dest);afterCopy(dest);
 }
 if(cancel.load())throw std::runtime_error("import cancelled");
}
// An unpublished copy has one owner, including while confirmation is open.
class Snapshot {
 fs::path folder,extended;
public:
 explicit Snapshot(fs::path path):folder(std::move(path)),extended(ioPath(folder)){
  if(!fs::create_directory(extended))throw std::runtime_error("staging collision");
 }
 Snapshot(const Snapshot&)=delete;
 Snapshot& operator=(const Snapshot&)=delete;
 ~Snapshot(){std::error_code ignored;fs::remove_all(extended,ignored);}
 const fs::path& path() const{return folder;}
};
inline std::unique_ptr<Snapshot> ShortWorkFolder(const fs::path& source,const fs::path& local,const fs::path& relativeInf){
 if(!local.is_absolute()||GetDriveTypeW(local.root_path().c_str())!=DRIVE_FIXED)throw std::runtime_error("local staging unavailable");
 NoReparse(local);
 const auto stage=plainPath(fs::canonical(ioPath(local)))/L"Fixmere"/L"NetStage";
 if(!Separate(source,stage))throw std::runtime_error("overlapping package and staging path");
 static std::atomic<unsigned> serial{0};
 const auto work=stage/(std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++serial));
 if(!net_windows::setupPath(work/relativeInf))throw PathTooLong{};
 for(const auto& folder:{stage.parent_path(),stage}){fs::create_directory(ioPath(folder));NoReparse(folder);}
 return std::make_unique<Snapshot>(work);
}
inline fs::path PackageFolder(const fs::path& inf,const fs::path& root){
 const auto parent=inf.parent_path();
 if(parent==root||!Within(parent,root))return parent;
 return root / *parent.lexically_relative(root).begin();
}
inline std::unique_ptr<Snapshot> SnapshotPackage(fs::path& inf,const fs::path& root,const fs::path& local){
 const auto source=PackageFolder(inf,root);
 if(source==source.root_path())throw std::runtime_error("invalid package path");
 NoReparse(source);
 const auto canonical=plainPath(fs::canonical(ioPath(source)));
 const auto relative=inf.lexically_relative(source);
 auto snapshot=ShortWorkFolder(canonical,local,relative);
 std::atomic<bool> cancel{false};
 CopyPackage(canonical,snapshot->path(),cancel,[](const fs::path&){},true);
 inf=snapshot->path()/relative;
 return snapshot;
}
// weakly_canonical on a missing \?\ path walks every ancestor and can fail with access denied on profile
// folders; canonicalise only the nearest existing ancestor and append the missing tail.
inline fs::path ResolvedRoot(const fs::path& path){
 fs::path existing=path.lexically_normal(),rest;
 while(existing!=existing.root_path()&&GetFileAttributesW(ioPath(existing).c_str())==INVALID_FILE_ATTRIBUTES){
  rest=rest.empty()?existing.filename():existing.filename()/rest;existing=existing.parent_path();
 }
 const auto base=plainPath(fs::canonical(ioPath(existing)));return rest.empty()?base:base/rest;
}
inline bool ImportNetInf(const fs::path& inf){
 if(net_windows::setupPath(inf))return net_windows::netInf(inf.c_str());
 const auto local=net_windows::environment(L"LOCALAPPDATA");
 if(local.empty())throw PathTooLong{};
 auto work=ShortWorkFolder(inf.parent_path(),local,L"driver.inf");
 const auto copy=work->path()/L"driver.inf";
 if(!CopyFileW(ioPath(inf).c_str(),copy.c_str(),TRUE))throw std::runtime_error("INF staging failed");
 return net_windows::netInf(copy.c_str());
}
using FileSet=std::map<fs::path,std::pair<uintmax_t,fs::file_time_type>>;
inline FileSet PackageFiles(const fs::path& folder,const std::atomic<bool>& cancel){
 NoReparse(folder);
 FileSet files;
 for(const auto& entry:fs::recursive_directory_iterator(ioPath(folder))){
  if(cancel.load())throw std::runtime_error("import cancelled");
  const DWORD attributes=GetFileAttributesW(entry.path().c_str());
  if(attributes==INVALID_FILE_ATTRIBUTES||(attributes&FILE_ATTRIBUTE_REPARSE_POINT))
   throw std::runtime_error("unavailable/reparse path");
  if(!(attributes&FILE_ATTRIBUTE_DIRECTORY))
   files.emplace(entry.path().lexically_relative(ioPath(folder)),std::make_pair(entry.file_size(),entry.last_write_time()));
 }
 if(cancel.load())throw std::runtime_error("import cancelled");
 return files;
}
inline std::wstring SourceRecord(const fs::path& source,const FileSet& files){
 std::wstring record=source.wstring()+L"\n";
 for(const auto& file:files)
  record+=file.first.wstring()+L"\t"+std::to_wstring(file.second.first)+L"\t"+
   std::to_wstring(file.second.second.time_since_epoch().count())+L"\n";
 return record;
}
inline bool SamePayload(const FileSet& source,const FileSet& copy){
 return source.size()==copy.size()&&std::equal(source.begin(),source.end(),copy.begin(),
  [](const auto& a,const auto& b){return a.first==b.first&&a.second.first==b.second.first;});
}
inline fs::path ExistingImport(const fs::path& root,const FileSet& files,const std::wstring& record,const std::atomic<bool>& cancel){
 for(const auto& entry:fs::directory_iterator(ioPath(root))){
  if(cancel.load())throw std::runtime_error("import cancelled");
  if(entry.path().filename().wstring().rfind(L"Imported-",0)!=0)continue;
  const auto folder=plainPath(entry.path()),payload=folder/L"files";
  try{
   auto marker=folder/L".fixmere-source";
   if(!fs::exists(ioPath(marker)))marker=folder/L".waymark-source";
   NoReparse(marker);
   if(fs::file_size(ioPath(marker))!=record.size()*sizeof(wchar_t))continue;
   std::ifstream input(ioPath(marker),std::ios::binary);
   std::wstring saved(record.size(),L'\0');
   if(!input.read(reinterpret_cast<char*>(saved.data()),std::streamsize(saved.size()*sizeof(wchar_t)))||saved!=record)continue;
   if(SamePayload(files,PackageFiles(payload,cancel)))return payload;
  }catch(const std::exception&){
   if(cancel.load())throw;
  }
 }
 return {};
}
inline fs::path Stage(const fs::path& rawSource,const fs::path& rawRoot,std::atomic<bool>& cancel
#ifdef NETWORK_RESCUE_TEST
 ,const std::function<void(const fs::path&)>& afterCopy={},
 const std::function<uint64_t(const fs::path&)>& availableSpace={}
#endif
 ){
 const auto input=absolutePath(rawSource),output=absolutePath(rawRoot);
 NoReparse(input);const auto source=plainPath(fs::canonical(ioPath(input))),root=ResolvedRoot(output);
 if(!Separate(source,root))throw std::runtime_error("overlapping source and toolkit");
 // A drive root is never a package: an INF at the top of a USB stick would otherwise copy the whole stick.
 if(source==source.root_path())throw std::runtime_error("a drive root is not a driver package; choose the package folder");
 bool inf=false,longInf=false;
 const auto validInf=[&](const fs::path& path){
  if(_wcsicmp(path.extension().c_str(),L".inf"))return false;
  try{return ImportNetInf(path);}catch(const PathTooLong&){longInf=true;return false;}
 };
 const auto files=PackageFiles(source,cancel);
 for(const auto& file:files){
  if(cancel.load())throw std::runtime_error("import cancelled");
  if(validInf(source/file.first)){inf=true;break;}
 }
 if(!cancel.load()&&!inf&&longInf)throw PathTooLong{};
 if(cancel.load()||!inf)throw std::runtime_error("cancelled or no network or Bluetooth INF files");
 fs::create_directories(ioPath(output));NoReparse(output);
 // Serialise imports into this toolkit, including from two Fixmere Network windows.
 const auto lockPath=root.parent_path()/L".fixmere-import.lock";
 const HANDLE lock=CreateFileW(ioPath(lockPath).c_str(),GENERIC_WRITE|DELETE,0,nullptr,
  CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
 if(lock==INVALID_HANDLE_VALUE){
  const DWORD error=GetLastError();
  if(error==ERROR_SHARING_VIOLATION||error==ERROR_FILE_EXISTS||error==ERROR_ALREADY_EXISTS||error==ERROR_ACCESS_DENIED)throw ImportBusy{};
  if(error==ERROR_DISK_FULL||error==ERROR_HANDLE_DISK_FULL)throw ImportSpace{root.root_path().wstring()};
  throw std::runtime_error("cannot lock import folder");
 }
 const auto close=[](void* handle){CloseHandle(handle);};
 const std::unique_ptr<void,decltype(close)> importLock(lock,close);
 const auto record=SourceRecord(source,files);
 if(auto existing=ExistingImport(root,files,record,cancel);!existing.empty())return existing;
 ULARGE_INTEGER available{};
#ifdef NETWORK_RESCUE_TEST
 if(availableSpace)available.QuadPart=availableSpace(root);
 else
#endif
 if(!GetDiskFreeSpaceExW(ioPath(root).c_str(),&available,nullptr,nullptr))
  throw std::runtime_error("cannot check free space on the import drive");
 uint64_t remaining=available.QuadPart;
 const auto reserve=[&](uint64_t bytes){
  if(bytes>remaining)throw ImportSpace{root.root_path().wstring()};
  remaining-=bytes;
 };
 reserve(record.size()*sizeof(wchar_t));
 for(const auto& file:files)reserve(file.second.first);
 // The source record and payload become visible together when staging is renamed.
 static std::atomic<unsigned> serial{0};
 const auto id=std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++serial);
 const auto target=root/(L"Imported-"+id);
 Snapshot stage(root.parent_path()/(L".fixmere-import-incomplete-"+id));
 const auto payload=stage.path()/L"files";
 inf=false;longInf=false;
 CopyPackage(source,payload,cancel,[&](const fs::path& dest){
#ifdef NETWORK_RESCUE_TEST
  if(afterCopy)afterCopy(dest);
#endif
  if(!inf)inf=validInf(dest);
 });
 if(!cancel.load()&&!inf&&longInf)throw PathTooLong{};
 if(cancel.load()||!inf||PackageFiles(source,cancel)!=files||
    !SamePayload(files,PackageFiles(payload,cancel)))throw std::runtime_error("cancelled or package changed during import");
 std::ofstream marker(ioPath(stage.path()/L".fixmere-source"),std::ios::binary);
 marker.write(reinterpret_cast<const char*>(record.data()),std::streamsize(record.size()*sizeof(wchar_t)));
 marker.close();
 if(!marker)throw std::runtime_error("cannot save import source");
 if(cancel.load())throw std::runtime_error("import cancelled");
 fs::rename(ioPath(stage.path()),ioPath(target));
 return target/L"files";
}
}
