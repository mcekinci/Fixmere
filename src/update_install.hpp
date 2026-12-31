#pragma once
#include "home_update_check.hpp"
#include "update_crypto.hpp"
#include "packed_runtime.hpp"
#include "install_plan.hpp"
#include "file_version.hpp"
#include <set>
#include <thread>
#include <map>
#include <array>
#include <fstream>
#pragma comment(lib,"user32.lib")

namespace updater {
namespace fs=std::filesystem;
using secure_launch::Handle;
using home_updates::Result;
using home_updates::Asset;
using home_updates::Transfer;
using install_plan::entry;
using install_plan::Entry;
enum class Mode { Page, Packed, Plain, Setup, Files };
struct Target {
 Mode mode=Mode::Page;
 fs::path launcher;
 std::wstring reason;
 std::wstring distribution=L"Unidentified Fixmere copy";
};
inline std::wstring wide(const std::string& s){return {s.begin(),s.end()};}
inline std::wstring environment(LPCWSTR name){
 wchar_t value[32768]{};
 DWORD n=GetEnvironmentVariableW(name,value,_countof(value));
 return n&&n<_countof(value)?value:L"";
}
inline bool writable(const fs::path& folder){
 DWORD flags=0;
 if(!GetVolumeInformationW(folder.root_path().c_str(),nullptr,0,nullptr,nullptr,&flags,nullptr,0)||
    (flags&FILE_READ_ONLY_VOLUME))return false;

 return bool(secure_launch::DirectoryChain::openDirectory(folder.native(),FILE_ADD_FILE));
}
inline std::wstring stamp(const fs::path& path){
 if(!path.is_absolute())return {};
 auto image=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
 if(!image)return {};
 wchar_t id[32]{};
 int length=LoadStringW(image,4901,id,_countof(id));
 FreeLibrary(image);
 return std::wstring(id,length);
}
inline std::wstring idFor(Mode mode){
 switch(mode){
 case Mode::Packed:return L"suite";
 case Mode::Setup:return L"setup";
 case Mode::Plain:return L"plain";
 case Mode::Files:return L"filemanager";
 default:return {};
 }
}
inline Target detect(const std::wstring& id,Mode expected,const fs::path& launcher,bool access){
 if(id==L"pe")return {Mode::Page,{},L"Update the PE drive from Windows.",L"Fixmere PE"};
 if(expected==Mode::Page||id!=idFor(expected))
  return {Mode::Page,{},L"The package identity is missing or does not match this installation. Use the release page."};
 auto label=expected==Mode::Setup?L"Fixmere installed with Setup":
  expected==Mode::Files?L"Fixmere Files (standalone File Manager)":
  expected==Mode::Plain?L"Fixmere portable (folder of files)":L"Fixmere portable (single Fixmere.exe)";
 if(!access)return {Mode::Page,{},L"Fixmere cannot write to this folder. Use the release page.",label};
 return {expected,launcher,{},label};
}
inline bool peSession(){
 HKEY key{};
 auto status=RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\MiniNT",0,KEY_QUERY_VALUE|KEY_WOW64_64KEY,&key);
 if(key)RegCloseKey(key);
 return !install_plan::absent(status)||stamp(fs::path(checked_tools::root())/L"FixmerePE.exe")==L"pe";
}
inline bool registeredSetup(const fs::path& root,const std::wstring& arch){
 wchar_t folder[32768]{};
 DWORD size=sizeof(folder);
 HKEY key{};
 if(RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Fixmere",
  0,KEY_QUERY_VALUE|(arch==L"x64"?KEY_WOW64_64KEY:0),&key))return false;
 auto status=RegGetValueW(key,nullptr,L"InstallLocation",RRF_RT_REG_SZ,nullptr,folder,&size);
 RegCloseKey(key);
 return status==ERROR_SUCCESS&&checked_tools::equal(root.native(),folder)&&
  entry((root/install_plan::fileList).native())==Entry::File;
}
inline Target currentTarget(bool pe,bool files=false){
 if(pe)return detect(L"pe",Mode::Page,{},false);
 const fs::path root=checked_tools::root();
 auto ini=root/install_plan::marker;
 auto record=entry(ini.native());
 fs::path launcher=environment(files?L"FIXMERE_FILE_OWNER":L"FIXMERE_OWNER_EXE");
 const auto edition=environment(L"FIXMERE_EDITION");
 Mode expected=Mode::Page;
 std::wstring id;
 if(record==Entry::File&&!files&&!PortableEdition()&&launcher.empty()){
  wchar_t module[32768]{},distribution[32]{},arch[32]{};
  DWORD n=GetModuleFileNameW(nullptr,module,_countof(module));
  GetPrivateProfileStringW(L"Fixmere",L"Distribution",L"",distribution,_countof(distribution),ini.c_str());
  GetPrivateProfileStringW(L"Fixmere",L"Architecture",L"",arch,_countof(arch),ini.c_str());
  launcher=module;id=distribution;
  if(n&&n<_countof(module)&&checked_tools::equal(arch,sizeof(void*)==8?L"x64":L"x86")&&
     registeredSetup(root,arch)&&checked_tools::equal(launcher.filename().native(),L"FixmereHome.exe"))
   expected=Mode::Setup;
 }else if(record==Entry::Missing&&(files||PortableEdition())&&launcher.is_absolute()&&
          checked_tools::equal(root.native(),environment(L"FIXMERE_RUNTIME_ROOT"))){
  id=stamp(launcher);
  bool same=checked_tools::equal(launcher.parent_path().native(),root.native());
  if(files&&edition==L"Files"&&!same&&checked_tools::equal(launcher.filename().native(),L"File Manager.exe"))
   expected=Mode::Files;
  if(!files&&(checked_tools::equal(launcher.filename().native(),L"Fixmere.exe")||
              checked_tools::equal(launcher.filename().native(),L"Waymark.exe"))){
   if(same&&PlainEdition())expected=Mode::Plain;
   if(!same&&(edition.empty()||edition==L"Packed"))expected=Mode::Packed;
  }
 }
 if(expected==Mode::Page||id!=idFor(expected))return detect(id,expected,{},false);
 DWORD attr=GetFileAttributesW(launcher.c_str());
 secure_launch::DirectoryChain location;
 bool access=launcher.is_absolute()&&location.open(launcher.parent_path().native(),0,true)&&attr!=INVALID_FILE_ATTRIBUTES&&
  !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_READONLY));
 location.parents.clear();
 return detect(id,expected,launcher,access&&writable(launcher.parent_path()));
}
inline std::string package(Mode mode,const std::string& version){
 switch(mode){
 case Mode::Files:return "Fixmere-File-Manager-"+version+".zip";
 case Mode::Setup:return "Fixmere-Setup-"+version+".exe";
 case Mode::Packed:return "Fixmere-Suite-"+version+".zip";
 case Mode::Plain:return "Fixmere-Portable-Plain-"+version+".zip";
 default:return {};
 }
}
struct Plan {
 Asset sums,signature,payload;
 bool ready()const{return payload.size!=0;}
};
inline Plan plan(const Result& r,Mode mode){
 if(mode==Mode::Page||r.state!=home_updates::State::Newer||!home_updates::safeUrl(r.url)||
    home_updates::compare(r.version,FIXMERE_VERSION_ASCII)!=1||r.version.front()=='v')return {};
 auto tag=r.url.substr(r.url.rfind('/')+1);
 if(tag!=r.version&&tag!="v"+r.version)return {};
 auto find=[&](const std::string& name,size_t limit){
  Asset result;
  for(const auto& item:r.assets)if(item.name==name){
   if(result.size||!item.size||item.size>limit||item.url!=FIXMERE_RELEASE_URL "download/"+tag+"/"+name)return Asset{};
   result=item;
  }
  return result;
 };
 Plan p{find("SHA256SUMS.txt",65536),find("SHA256SUMS.txt.sig",64),find(package(mode,r.version),128*1024*1024)};
 return p.sums.size&&p.signature.size==64?p:Plan{};
}
inline bool skipped(const std::wstring& path,const std::string& version,bool save=false){
 if(path.empty()||!home_updates::versionParts(version))return false;
 auto value=wide(version);
 if(save)return WritePrivateProfileStringW(L"HomeUpdates",L"Skip",value.c_str(),path.c_str())!=FALSE;
 wchar_t text[64]{};
 GetPrivateProfileStringW(L"HomeUpdates",L"Skip",L"",text,_countof(text),path.c_str());
 return value==text;
}
struct Lock {
 Handle file;
 bool acquire(const fs::path& root){
  file=Handle(CreateFileW((root/L"update.lock").c_str(),GENERIC_READ|DELETE,0,nullptr,CREATE_NEW,
               FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_DELETE_ON_CLOSE,nullptr));
  return bool(file);
 }
};
// Keep the directory in place while permitting child creation and renames.
inline Handle pinFolder(const fs::path& path){
 Handle dir(CreateFileW(path.c_str(),FILE_TRAVERSE|READ_CONTROL,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
    OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
 BY_HANDLE_FILE_INFORMATION info{};
 if(!dir||!GetFileInformationByHandle(dir.value,&info)||
    (info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))!=FILE_ATTRIBUTE_DIRECTORY)return Handle();
 return dir;
}
inline bool privateFolder(const fs::path& path){
 PSECURITY_DESCRIPTOR sd=nullptr;
 if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
    L"O:BAD:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)",SDDL_REVISION_1,&sd,nullptr))return false;
 SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
 bool ok=CreateDirectoryW(path.c_str(),&sa)!=FALSE;
 LocalFree(sd);
 return ok;
}
inline bool runWait(const fs::path& exe,std::wstring args){
 std::wstring line=L"\""+exe.native()+L"\" "+args;
 STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};
 si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
 if(!CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,
    exe.parent_path().c_str(),&si,&pi))return false;
 Handle process(pi.hProcess),thread(pi.hThread);
 DWORD code=1;
 return WaitForSingleObject(process.value,INFINITE)==WAIT_OBJECT_0&&GetExitCodeProcess(process.value,&code)&&code==0;
}
inline bool extract(const fs::path& file,const fs::path& target,Mode mode){
 wchar_t system[MAX_PATH]{};
 if(!GetSystemDirectoryW(system,MAX_PATH)||!CreateDirectoryW(target.c_str(),nullptr))return false;
 return runWait(fs::path(system)/L"tar.exe",L"-xf \""+file.native()+L"\" -C \""+target.native()+
   L"\""+(mode==Mode::Packed?L" Fixmere.exe \"File Manager.exe\"":mode==Mode::Files?L" \"File Manager.exe\"":L""));
}
// One of our own programs, by the product name in its version resource. Anything else in the folder belongs to the technician.
inline bool ownProgram(const fs::path& path){
 const auto block=fileVersionBlock(path.native());
 wchar_t* name=nullptr;UINT length=0;
 return !block.empty()&&VerQueryValueW(block.data(),L"\\StringFileInfo\\040904B0\\ProductName",reinterpret_cast<void**>(&name),&length)&&
        length&&(!wcscmp(name,L"Fixmere")||!wcscmp(name,L"Waymark"));
}
struct Change {
 fs::path live,backup,source; // no source: a program the new version no longer has
 bool saved=false,put=false;
};
struct Transaction {
 std::vector<Change> changes;
 std::map<fs::path,Handle> directories;
 bool hold(const fs::path& path){
  if(directories.count(path))return true;
  auto dir=pinFolder(path);
  if(!dir)return false;
  directories.emplace(path,std::move(dir));
  return true;
 }
 bool committed=false,handoff=false;
 // Written before any file changes and removed after commit or rollback. If the update is stopped (power loss, killed),
 // it is still there, and recover() puts the original files back at the next start or before the next update.
 // Its last line is "done" once the new version has started: from then on only the backups are left to remove.
 fs::path journal;
 static fs::path journalOf(const fs::path& root){return root/L".fixmere-update-journal";}
 bool record(const fs::path& root){
  std::wstring text;
  for(auto& c:changes)text+=c.live.lexically_relative(root).native()+L'\t'+c.backup.lexically_relative(root).native()+L'\t'+
                            (entry(c.live.native())==Entry::File?L'1':L'0')+L'\n';
  if(!install_plan::writeNew(journalOf(root).native(),std::string_view(reinterpret_cast<const char*>(text.data()),text.size()*sizeof(wchar_t))))return false;
  journal=journalOf(root);return true;
 }
 static bool recoverJournal(const fs::path& root,const fs::path& path,bool& restored){
  if(entry(path.native())==Entry::Missing)return true;
  std::string raw;{std::ifstream in(path,std::ios::binary);raw.assign(std::istreambuf_iterator<char>(in),{});}
  const std::wstring text(reinterpret_cast<const wchar_t*>(raw.data()),raw.size()/sizeof(wchar_t));
  std::vector<std::array<std::wstring,3>> lines;
  bool done=false;
  for(size_t at=0,end;(end=text.find(L'\n',at))!=text.npos;at=end+1){ // a line cut short by a crash has no newline: no file had changed yet
   const auto line=text.substr(at,end-at);const auto a=line.find(L'\t'),b=a==line.npos?a:line.find(L'\t',a+1);
   if(line==L"done"){done=true;continue;}
   if(b==line.npos||done)return false;
   std::array<std::wstring,3> parts{line.substr(0,a),line.substr(a+1,b-a-1),line.substr(b+1)};
   if(!install_plan::safeTree(root.native(),parts[0])||!install_plan::safeTree(root.native(),parts[1])||(parts[2]!=L"0"&&parts[2]!=L"1"))return false;
   lines.push_back(std::move(parts));
  }
  bool ok=true;
  if(done){
   for(const auto& line:lines)ok=(DeleteFileW((root/line[1]).c_str())||install_plan::absent(GetLastError()))&&ok;
   if(ok)DeleteFileW(path.c_str()); // otherwise an old program is still running: the next start tries again
   return true;
  }
  // Files change in the order of the list, so an original without a backup before a changed one is lost: touch nothing then.
  bool changed=false;
  for(auto it=lines.rbegin();it!=lines.rend();++it){
   const bool saved=entry((root/(*it)[1]).native())==Entry::File,live=entry((root/(*it)[0]).native())==Entry::File;
   if((*it)[2]==L"1"&&!saved&&(changed||!live))return false;
   changed=changed||saved||((*it)[2]==L"0"&&live);
  }
  restored=restored||changed;
  for(auto it=lines.rbegin();it!=lines.rend();++it){
   const auto live=root/(*it)[0],backup=root/(*it)[1];
   if(entry(backup.native())==Entry::File){
    if(MoveFileExW(backup.c_str(),live.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))continue;
    const auto trash=live.native()+L".fixmere-trash"; // the live copy is running: a running image can be renamed, not replaced
    DeleteFileW(trash.c_str());
    ok=MoveFileExW(live.c_str(),trash.c_str(),MOVEFILE_WRITE_THROUGH)&&MoveFileExW(backup.c_str(),live.c_str(),MOVEFILE_WRITE_THROUGH)&&ok;
    MoveFileExW(trash.c_str(),nullptr,MOVEFILE_DELAY_UNTIL_REBOOT);
   }else if((*it)[2]==L"0"&&!DeleteFileW(live.c_str())&&!install_plan::absent(GetLastError()))ok=false;
  }
  return ok&&DeleteFileW(path.c_str());
 }
 static bool recover(const fs::path& root,bool* restored=nullptr){
  bool changed=false;
  const bool ok=recoverJournal(root,root/L".waymark-update-journal",changed)&&recoverJournal(root,journalOf(root),changed);
  if(restored)*restored=changed;
  return ok;
 }
 bool rollback(){
  bool ok=true;
  for(auto it=changes.rbegin();it!=changes.rend();++it){
   if(it->put&&DeleteFileW(it->live.c_str()))it->put=false;
   if(it->saved&&MoveFileW(it->backup.c_str(),it->live.c_str()))it->saved=false;
   if(it->put||it->saved)ok=false;
  }
  if(ok&&!journal.empty()&&DeleteFileW(journal.c_str()))journal.clear();
  return ok;
 }
 ~Transaction(){if(!committed)rollback();}
 bool stage(const fs::path& from,const fs::path& root,Mode mode,const fs::path& starterAlias={}){
  const auto starter=mode==Mode::Files?L"File Manager.exe":L"Fixmere.exe";
  std::set<std::wstring,install_plan::PathLess> kept;
  if(entry((from/starter).native())!=Entry::File)return false;
  for(auto& member:fs::recursive_directory_iterator(from)){
   auto path=member.path(),relative=path.lexically_relative(from);
   if(!install_plan::safeRelative(relative.native()))return false;
   auto kind=entry(path.native());
   if(kind==Entry::Directory)continue;
   if(kind!=Entry::File)return false;
   if(mode!=Mode::Plain&&relative!=starter&&
      !(mode==Mode::Packed&&relative==L"File Manager.exe"&&entry((root/relative).native())==Entry::File))continue; /* the Suite: File Manager.exe only where it is */
   const auto installed=relative==starter&&!starterAlias.empty()?starterAlias:relative;
   auto live=root/installed;
   auto backup=relative==starter?root/(mode==Mode::Files?L"File Manager.old.exe":L"Fixmere.old.exe"):fs::path(live.native()+L".fixmere-old");
   if(!install_plan::safeTree(root.native(),installed.native())||entry(backup.native())!=Entry::Missing)return false;
   kept.insert(relative.native());
   changes.emplace_back();
   auto& c=changes.back();
   c.live=live;c.backup=backup;c.source=path;
   auto parent=root;
   if(!hold(root))return false;
   for(const auto& part:relative.parent_path()){
    parent/=part;
    if(!CreateDirectoryW(parent.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
    if(!hold(parent))return false;
   }
  }
  std::error_code error;
  if(mode==Mode::Plain&&install_plan::safeTree(root.native(),L"Apps\\x"))
   for(fs::recursive_directory_iterator it(root/L"Apps",fs::directory_options::skip_permission_denied,error),end;!error&&it!=end;it.increment(error)){
    const auto path=it->path(),relative=path.lexically_relative(root);
    if(!checked_tools::equal(path.extension().native(),L".exe")||kept.count(relative.native())||
       !install_plan::safeTree(root.native(),relative.native())||entry(path.native())!=Entry::File||!ownProgram(path))continue;
    Change retired;retired.live=path;retired.backup=path.native()+L".fixmere-old";
    if(entry(retired.backup.native())!=Entry::Missing)return false;
    changes.push_back(std::move(retired));
   }
  return !changes.empty();
 }
 template<class Start> bool apply(const Target& target,Start launch){
  if(changes.empty()||!record(target.launcher.parent_path()))return false;
  for(auto& c:changes){
   auto before=entry(c.live.native());
   if(before==Entry::File){
    if(!MoveFileW(c.live.c_str(),c.backup.c_str()))return false;
    c.saved=true;
   }else if(before!=Entry::Missing)return false;
   if(c.source.empty())continue;
   if(!CopyFileW(c.source.c_str(),c.live.c_str(),TRUE))return false;
   c.put=true;
  }
  auto pin=secure_launch::pinExecutable(target.launcher.native());
  if(!pin)return false;
  Handle source;
  for(auto& c:changes)if(c.live==target.launcher)source=secure_launch::pinExecutable(c.source.native());
  auto hash=secure_launch::sha256(pin.value);
  if(!source||hash.empty()||hash!=secure_launch::sha256(source.value)||!launch(target.launcher))return false;
  committed=true;
  {
   Handle log(CreateFileW(journal.c_str(),FILE_APPEND_DATA,0,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
   DWORD n=0;
   if(log&&WriteFile(log.value,L"done\n",5*sizeof(wchar_t),&n,nullptr))FlushFileBuffers(log.value);
  }
  bool clean=true;
  for(auto& c:changes)if(c.saved&&(!handoff||c.live!=target.launcher))clean=DeleteFileW(c.backup.c_str())&&clean;
  if(clean)DeleteFileW(journal.c_str());
  journal.clear();
  return true;
 }
};
// The packed bootstrap rebuilds its command line, so also carry the one-shot
// handoff in the child environment. No paths are accepted from this channel.
// Identify backups by path AND file identity. An argument or an environment
// variable alone must never authorize deletion in a portable folder.
inline Bytes identity(const fs::path& path,HANDLE h){
 BY_HANDLE_FILE_INFORMATION info{};
 if(!GetFileInformationByHandle(h,&info)||info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))return {};
 const DWORD ids[]={info.dwVolumeSerialNumber,info.nFileIndexLow,info.nFileIndexHigh,
   info.ftCreationTime.dwLowDateTime,info.ftCreationTime.dwHighDateTime};
 auto text=path.native();
 CharUpperBuffW(text.data(),DWORD(text.size()));
 return sha(Bytes(reinterpret_cast<const char*>(ids),sizeof(ids))+
            Bytes(reinterpret_cast<const char*>(text.data()),text.size()*sizeof(wchar_t)));
}
inline Bytes backupId(const fs::path& path){
 Handle h(CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
          nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
 return h?identity(path,h.value):Bytes{};
}
inline void retire(fs::path path,Bytes expected){
 if(expected.size()!=32)return;
 for(int i=0;i<100;++i){
  Handle h(CreateFileW(path.c_str(),DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
         nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
  if(h){
   if(identity(path,h.value)!=expected)return;
   FILE_DISPOSITION_INFO disposition{TRUE};
   if(SetFileInformationByHandle(h.value,FileDispositionInfo,&disposition,sizeof(disposition)))return;
  }else if(install_plan::absent(GetLastError()))return;
  Sleep(100);
 }
}
inline bool restart(const fs::path& path,const std::string& version,const fs::path& directory={},const Bytes& home={}){
 GUID guid{};
 if(FAILED(CoCreateGuid(&guid)))return false;
 wchar_t id[40]{};
 if(!StringFromGUID2(guid,id,40))return false;
 const auto name=std::wstring(L"Local\\Fixmere.Update.")+id;
 Handle event(CreateEventW(nullptr,TRUE,FALSE,name.c_str()));
 if(!event||GetLastError()==ERROR_ALREADY_EXISTS)return false;
 if(!directory.empty()){
  auto launcher=backupId(path.parent_path()/(checked_tools::equal(path.filename().native(),L"File Manager.exe")?L"File Manager.old.exe":L"Fixmere.old.exe"));
  if(launcher.size()!=32)return false;
  if(!install_plan::writeNew((directory/id).native(),launcher+home))return false;
 }
 const auto token=wide(version)+L" "+FIXMERE_VERSION_TEXT L" "+id;
 if(!SetEnvironmentVariableW(L"FIXMERE_AFTER_UPDATE",token.c_str()))return false;
 auto error=secure_launch::create(path.native(),L"--after-update " FIXMERE_VERSION_TEXT);
 SetEnvironmentVariableW(L"FIXMERE_AFTER_UPDATE",nullptr);
 return !error&&WaitForSingleObject(event.value,90000)==WAIT_OBJECT_0;
}
inline void homeReady(const std::wstring& old){
 auto token=environment(L"FIXMERE_AFTER_UPDATE");
 const bool bridge=token.empty();
 if(bridge)token=environment(L"WAYMARK_AFTER_UPDATE");
 SetEnvironmentVariableW(L"FIXMERE_AFTER_UPDATE",nullptr);
 SetEnvironmentVariableW(L"WAYMARK_AFTER_UPDATE",nullptr);
 const std::wstring prefix=FIXMERE_VERSION_TEXT L" ";
 if(token.rfind(prefix,0)!=0)return;
 auto end=token.find(L' ',prefix.size());
 if(end==token.npos||token.size()-end!=39)return;
 auto previous=token.substr(prefix.size(),end-prefix.size());
 if((!old.empty()&&previous!=old)||previous.empty()||previous.find_first_not_of(L"0123456789.")!=previous.npos)return;
 auto id=token.substr(end+1);
 GUID guid{};
 if(FAILED(CLSIDFromString(id.c_str(),&guid)))return;
 const auto eventName=(bridge?L"Local\\Waymark.Update.":L"Local\\Fixmere.Update.")+id;
 Handle event(OpenEventW(EVENT_MODIFY_STATE,FALSE,eventName.c_str()));
 if(!event)return;
 auto notify=[&]{return SetEvent(event.value)!=FALSE;};
 const bool fileUpdate=environment(L"FIXMERE_EDITION")==L"Files";
 if(!PortableEdition()&&!fileUpdate){notify();return;}
 const auto local=fixmere_local::folder();
 auto dir=fs::path(local)/L"updates"/FIXMERE_VERSION_TEXT;
 secure_launch::DirectoryChain chain;
 if(local.empty()||!chain.open(dir.native(),0,true)){notify();return;}
 auto storage=pinFolder(dir);
 if(!storage||!secure_launch::protectedObject(storage.value,true)){notify();return;}
 auto record=secure_launch::pinExecutable((dir/id).native());
 Bytes data(65,0);DWORD n=0;
 if(!record||!ReadFile(record.value,data.data(),65,&n,nullptr)||(n!=32&&n!=64)){notify();return;}
 record.reset();
 auto path=fs::path(environment(fileUpdate?L"FIXMERE_FILE_OWNER":L"FIXMERE_OWNER_EXE")).parent_path()/(fileUpdate?L"File Manager.old.exe":bridge?L"Waymark.old.exe":L"Fixmere.old.exe");
 wchar_t module[32768]{};
 GetModuleFileNameW(nullptr,module,_countof(module));
 if(!notify())return;
 try{
  std::thread(retire,path,data.substr(0,32)).detach();
  if(n==64)std::thread(retire,fs::path(std::wstring(module)+(bridge?L".waymark-old":L".fixmere-old")),data.substr(32,32)).detach();
 }catch(...){}

}
enum class Repair {None,Restored,Failed};
// At every start of a portable copy: an update that was stopped part-way is put right now, not when the next one is installed.
inline Repair repairInterrupted(bool files){
 const auto owner=fs::path(environment(files?L"FIXMERE_FILE_OWNER":L"FIXMERE_OWNER_EXE"));
 if(!owner.is_absolute())return Repair::None;
 const auto root=owner.parent_path();
 if(entry(Transaction::journalOf(root).native())==Entry::Missing&&entry((root/L".waymark-update-journal").native())==Entry::Missing)return Repair::None;
 secure_launch::DirectoryChain destination,held;
 if(!destination.open(root.native(),0,true))return Repair::Failed;
 const auto local=fixmere_local::folder();
 if(local.empty())return Repair::Failed;
 const auto updates=fs::path(local)/L"updates";
 Lock lock;
 if(entry(updates.native())!=Entry::Missing&&(!held.open(updates.native(),0,true)||!lock.acquire(updates)))return Repair::None; // the updater is still at work
 destination.parents.pop_back();
 auto pin=pinFolder(root);
 bool restored=false;
 if(!pin||!Transaction::recover(root,&restored))return Repair::Failed;
 return restored?Repair::Restored:Repair::None;
}
constexpr const wchar_t* repairTitle=L"An update was stopped part-way";
inline const wchar_t* repairText(Repair result){
 return result==Repair::Restored?L"Fixmere put the earlier files back. Close every Fixmere window, open Fixmere again, then check for updates.":
  L"Fixmere could not put every earlier file back. Download a fresh copy from the release page and replace this one. Your reports and settings are kept.";
}
inline bool setup(const fs::path& file,const Target& target,decltype(&runWait) run=runWait){
 auto root=target.launcher.parent_path().parent_path().parent_path().parent_path();
 return run(file,L"--quiet --root \""+root.native()+L"\"");
}
inline void sweep(const fs::path& updates){
 for(auto& child:fs::directory_iterator(updates)){
  auto name=child.path().filename().native();
  if(name.find_first_not_of(L"0123456789.")!=name.npos||
     !home_updates::versionParts(child.path().filename().string()))continue;
  auto dir=secure_launch::DirectoryChain::openDirectory(child.path().native(),READ_CONTROL);
  if(!dir||!secure_launch::protectedObject(dir.value,true)||
     (entry((child.path()/L".fixmere-update").native())!=Entry::File&&
      entry((child.path()/L".waymark-update").native())!=Entry::File))continue;
  dir.reset();
  std::error_code ec;
  fs::remove_all(child.path(),ec);
 }
}
struct Job {
 Transfer transfer;
 Lock lock;
 fs::path directory,file;
 secure_launch::DirectoryChain held;
 Handle pinned,storage;
 std::wstring failure;
 bool owned=false;
 ~Job(){
  pinned.reset();storage.reset();
  if(owned){std::error_code ec;fs::remove_all(directory,ec);}
 }
 bool prepare(const std::string& version){
  auto local=fixmere_local::folder();
  if(local.empty()||!held.open(local,0,true))return false;
  auto updates=fs::path(local)/L"updates";
  if(!CreateDirectoryW(updates.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS)return false;
  if(!held.open(updates.native(),0,true))return false;
  if(!lock.acquire(updates)){failure=L"Another update may be running. Close it and try again.";return false;}
  sweep(updates);
  directory=updates/wide(version);
  owned=privateFolder(directory);
  if(!owned)return false;
  storage=pinFolder(directory);
  if(!storage||!secure_launch::protectedObject(storage.value,true)){owned=false;return false;}
  return install_plan::writeNew((directory/L".fixmere-update").native(),"Fixmere update v1");
 }
 template<class Get> Bytes download(const Plan& p,Get get,std::string_view key=publicKey()){
  if(!p.ready()||key.size()!=72)return {};
  auto sums=home_updates::fetchAsset(p.sums,transfer,false,get);
  auto sig=home_updates::fetchAsset(p.signature,transfer,false,get);
  if(!verified(sums,sig,key)){
   failure=L"Fixmere could not verify the release signature. No files were installed.";
   return {};
  }
  auto data=home_updates::fetchAsset(p.payload,transfer,true,get);
  if(data.empty()||!matches(sums,p.payload.name,data)){
   failure=L"The download was incomplete or its checksum did not match. No files were installed.";
   return {};
  }
  return data;
 }
 bool fetch(const Result& r,const Target& target){
  auto p=plan(r,target.mode);
  if(!p.ready()||!prepare(r.version))return false;
  auto data=download(p,home_updates::getAsset);
  if(data.empty()||transfer.cancel)return false;
  file=directory/wide(p.payload.name);
  if(!install_plan::writeNew(file.native(),data))return false;
  pinned=secure_launch::pinExecutable(file.native());
  return pinned&&secure_launch::sha256(pinned.value)==wide(hex(sha(data)))&&!transfer.cancel;
 }
 bool install(const Target& target,const std::string& version){
  if(!pinned||target.mode==Mode::Page||file.filename()!=wide(package(target.mode,version)))return false;
  auto live=currentTarget(peSession(),target.mode==Mode::Files);
  if(live.mode!=target.mode||live.launcher!=target.launcher)return false;
  if(target.mode==Mode::Setup){
   if(stamp(file)!=L"setup"||!setup(file,target)){failure=L"Setup could not finish. Close all Fixmere tools and retry from the release page.";return false;}
   if(restart(target.launcher,version))return true;
   failure=L"Setup finished. Open Fixmere from the Start menu to continue.";
   return false;
  }
  auto stage=directory/L"files";
  if(!extract(file,stage,target.mode)){failure=L"Windows could not unpack the update. Download it from the release page.";return false;}
  auto starter=stage/(target.mode==Mode::Files?L"File Manager.exe":L"Fixmere.exe");
  if(stamp(starter)!=idFor(target.mode))return false;
  secure_launch::DirectoryChain destination;
  if(!destination.open(target.launcher.parent_path().native(),0,true))return false;
  if(!Transaction::recover(target.launcher.parent_path())){
   failure=L"An earlier update was stopped part-way and Fixmere could not put the original files back. Download a fresh copy from the release page.";return false;
  }
  Transaction tx;tx.handoff=true;
  if(!tx.hold(target.launcher.parent_path()))return false;
  destination.parents.pop_back();
  if(tx.stage(stage,target.launcher.parent_path(),target.mode,target.launcher.filename())&&
     tx.apply(target,[&](const fs::path& path){
      Bytes home;
      wchar_t module[32768]{};
      if(target.mode==Mode::Plain&&GetModuleFileNameW(nullptr,module,_countof(module))){
       for(auto& c:tx.changes)if(c.saved&&checked_tools::equal(c.live.native(),module))home=backupId(c.backup);
      }
      return restart(path,version,directory,home);
     }))return true;
  failure=tx.rollback()?L"Fixmere could not restart. The original files were kept. Close all Fixmere tools and retry.":
   L"Fixmere could not restore every original file. Keep the backups and download a fresh copy.";
  return false;
 }
};
}
