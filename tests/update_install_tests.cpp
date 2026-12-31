#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/update_install.hpp"
#include "../src/crash_dump_readiness.hpp"
#include "fixtures/update_planner_0995.hpp"
#include <cstdio>
#include <fstream>
#include <iostream>
using namespace updater;
using namespace home_updates;
#define CHECK(x) do{if(!(x)){std::cerr<<"Failed line "<<__LINE__<<" "<<#x<<"\n";return 1;}}while(false)
static Bytes read(const fs::path& p){
 std::ifstream stream(p,std::ios::binary);
 return {std::istreambuf_iterator<char>(stream),{}};
}
// A copy of this test with Fixmere's product name in its version resource.
static bool stampProgram(const fs::path& file){
 const auto node=[](const wchar_t* key,const std::wstring& value,const std::vector<Bytes>& children,WORD type=1){
  Bytes b(6,'\0');
  const auto pad=[&]{while(b.size()%4)b+='\0';};
  const auto text=[&](const std::wstring& s){b.append(reinterpret_cast<const char*>(s.c_str()),(s.size()+1)*sizeof(wchar_t));};
  text(key);pad();
  if(!value.empty())text(value);
  for(const auto& child:children){pad();b+=child;}
  const WORD head[]={WORD(b.size()),WORD(value.empty()?0:value.size()+1),type};
  memcpy(b.data(),head,sizeof(head));
  return b;
 };
 auto block=node(L"VS_VERSION_INFO",L"",{node(L"StringFileInfo",L"",{node(L"040904B0",L"",{node(L"ProductName",L"Fixmere",{})})})},0);
 wchar_t self[MAX_PATH]{};
 GetModuleFileNameW(nullptr,self,MAX_PATH);
 std::error_code error;
 if(!fs::copy_file(self,file,error))return false;
 const HANDLE edit=BeginUpdateResourceW(file.c_str(),FALSE);
 return edit&&UpdateResourceW(edit,MAKEINTRESOURCEW(16),MAKEINTRESOURCEW(VS_VERSION_INFO),0x409,block.data(),DWORD(block.size()))&&EndUpdateResourceW(edit,FALSE);
}
static Bytes keyBlob(const fs::path& file){
 auto text=read(file);
 Bytes bytes;
 for(auto i=text.find('{')+1;i<text.size()&&isdigit((unsigned char)text[i]);i=text.find(',',i)+1)
  bytes+=char(atoi(text.c_str()+i));
 return bytes;
}
int wmain(int argc,wchar_t** argv){
 {
  constexpr auto oldReleases="https://github.com/mcekinci/Waymark/releases/";
  const auto downloads=std::string(oldReleases)+"download/v0.9.9.6/";
  Result bridge{State::Newer,"0.9.9.6",std::string(oldReleases)+"tag/v0.9.9.6"};
  bridge.assets={{"SHA256SUMS.txt",downloads+"SHA256SUMS.txt",400},
                 {"SHA256SUMS.txt.sig",downloads+"SHA256SUMS.txt.sig",64},
                 {"Waymark-Suite-0.9.9.6.zip",downloads+"Waymark-Suite-0.9.9.6.zip",100},
                 {"Waymark-Setup-0.9.9.6.exe",downloads+"Waymark-Setup-0.9.9.6.exe",100},
                 {"Waymark-Portable-Plain-0.9.9.6.zip",downloads+"Waymark-Portable-Plain-0.9.9.6.zip",100},
                 {"Waymark-File-Manager-0.9.9.6.zip",downloads+"Waymark-File-Manager-0.9.9.6.zip",100}};
  for(auto mode:{Mode::Packed,Mode::Setup,Mode::Plain,Mode::Files})CHECK(update_planner_0995::plan(bridge,mode).ready());
  Result next{State::Newer,"99.0.0.1",FIXMERE_RELEASE_URL "tag/v99.0.0.1"}; /* always later than the version under test */
  const auto nextDownloads=std::string(FIXMERE_RELEASE_URL "download/v99.0.0.1/");
  next.assets={{"SHA256SUMS.txt",nextDownloads+"SHA256SUMS.txt",400},
               {"SHA256SUMS.txt.sig",nextDownloads+"SHA256SUMS.txt.sig",64}};
  for(auto mode:{Mode::Packed,Mode::Setup,Mode::Plain,Mode::Files}){
   const auto asset=package(mode,next.version);
   next.assets.push_back({asset,nextDownloads+asset,100});
   CHECK(plan(next,mode).ready());
   next.assets.back().url=std::string(oldReleases)+"download/v99.0.0.1/"+asset;
   CHECK(!plan(next,mode).ready());
   next.assets.pop_back();
  }
  bridge.assets[2].url=FIXMERE_RELEASE_URL "download/v0.9.9.6/Waymark-Suite-0.9.9.6.zip";
  CHECK(!update_planner_0995::plan(bridge,Mode::Packed).ready());

  GUID guid{};
  wchar_t id[40]{};
  CHECK(SUCCEEDED(CoCreateGuid(&guid))&&StringFromGUID2(guid,id,_countof(id)));
  const auto previousEvent=std::wstring(L"Local\\Waymark.Update.")+id;
  Handle ready(CreateEventW(nullptr,TRUE,FALSE,previousEvent.c_str()));
  CHECK(ready);
  const auto handoff=std::wstring(FIXMERE_VERSION_TEXT L" 0.9.9.5 ")+id;
  CHECK(SetEnvironmentVariableW(L"FIXMERE_AFTER_UPDATE",nullptr));
  CHECK(SetEnvironmentVariableW(L"WAYMARK_AFTER_UPDATE",handoff.c_str()));
  homeReady(L"0.9.9.4");
  CHECK(WaitForSingleObject(ready.value,0)==WAIT_TIMEOUT);
  CHECK(SetEnvironmentVariableW(L"WAYMARK_AFTER_UPDATE",handoff.c_str()));
  homeReady(L"0.9.9.5");
  CHECK(WaitForSingleObject(ready.value,0)==WAIT_OBJECT_0&&environment(L"WAYMARK_AFTER_UPDATE").empty());
 }
 if(argc==2&&!wcscmp(argv[1],L"--bridge"))return 0;
 CHECK(argc==2);
 fs::path root=argv[1];
 CHECK(crash_dump::pagingText(L"?:\\pagefile.sys")==L"Automatic (Windows manages the paging file on every drive)");
 CHECK(crash_dump::pagingText(L"C:\\pagefile.sys 0 0")==L"C: system managed");
 CHECK(crash_dump::pagingText(L"C:\\pagefile.sys 4096 8192")==L"C: 4,096-8,192 MB");
 const auto key=keyBlob(root/"resources/update_public_key.inc"),other=keyBlob(root/"other.inc");
 const auto manifest=read(root/"SHA256SUMS.txt"),sig=read(root/"SHA256SUMS.txt.sig"),zip=read(root/"Fixmere-Suite-9.zip");
 CHECK(verified(manifest,sig,key)&&!verified(manifest+" ",sig,key)&&!verified(manifest,sig,other));
 CHECK(!verified(manifest,{},key)&&!verified(manifest,sig.substr(1),key)&&!verified(manifest,sig,{}));
 CHECK(matches(manifest,"Fixmere-Suite-9.zip",zip)&&!matches(manifest,"Fixmere-Suite-9.zip",zip+"x"));
 CHECK(!matches(manifest+manifest,"Fixmere-Suite-9.zip",zip));
 std::string assetList;
 for(auto name:{"SHA256SUMS.txt","SHA256SUMS.txt.sig","Fixmere-Suite-9.zip"}){
  if(!assetList.empty())assetList+=",";
  assetList+=std::string("{\"name\":\"")+name+"\",\"size\":"+std::to_string(fs::file_size(root/name))+
   ",\"browser_download_url\":\"" FIXMERE_RELEASE_URL "download/v9/"+name+"\"}";
 }
 auto json=std::string(R"({"tag_name":"v9","html_url":")" FIXMERE_RELEASE_URL R"json(tag/v9","prerelease":false,"draft":false,"body":"# News\n**Fix** [link](https://example.org)","assets":[)json")+assetList+"]}";
 auto r=parse(json,"1");
 CHECK(package(Mode::Files,"9")=="Fixmere-File-Manager-9.zip");
 for(auto mode:{Mode::Packed,Mode::Plain,Mode::Setup,Mode::Files}){
  auto copy=r;
  auto& asset=copy.assets.back();
  asset.name=package(mode,"9");asset.url=FIXMERE_RELEASE_URL "download/v9/"+asset.name;
  CHECK(detect(idFor(mode),mode,{},true).mode==mode);
  for(auto other:{Mode::Packed,Mode::Plain,Mode::Setup,Mode::Files,Mode::Page}){
   CHECK(plan(copy,other).ready()==(mode==other));
   CHECK(detect(idFor(other),mode,{},true).mode==(mode==other?mode:Mode::Page));
  }
  CHECK(detect(L"unknown",mode,{},true).mode==Mode::Page);
  CHECK(detect(L"pe",mode,{},true).mode==Mode::Page);
  asset.name.insert(asset.name.size()-4,"-x86");
  asset.url=FIXMERE_RELEASE_URL "download/v9/"+asset.name;
  CHECK(!plan(copy,mode).ready());
 }
 auto p=plan(r,Mode::Packed);
 CHECK(p.ready()&&!plan(r,Mode::Plain).ready()&&!plan(r,Mode::Page).ready());
 CHECK(reviewNotes(r.notes)=="News\r\nFix link\r\n"&&reviewNotes(std::string(18000,'a')).size()<=12288);
 auto beta=json;beta.replace(beta.find("false"),5,"true");
 CHECK(parseReleaseList("["+beta+"]","1").state==State::NoReleases);
 r.assets.pop_back();CHECK(!plan(r,Mode::Packed).ready());
 r=parse(json,"1");r.assets[0].url+="?";CHECK(!plan(r,Mode::Packed).ready());
 CHECK(cdnUrl(L"https://release-assets.githubusercontent.com/path?asset=x"));
 CHECK(!cdnUrl(L"https://objects.githubusercontent.com.attacker.invalid/path")&&!cdnUrl(L"http://objects.githubusercontent.com/x"));
 CHECK(!cdnUrl(L"https://objects.githubusercontent.com@" L"evil.invalid/x")&&!cdnUrl(L"https://objects.githubusercontent.com\\@" L"evil.invalid/x"));
 int calls=0;
 auto get=[&](const std::wstring& url,Download& d){
  ++calls;
  auto name=url.substr(url.rfind('/')+1);
  if(url.find(L"github.com/")!=url.npos)return Response{302,L"https://release-assets.githubusercontent.com/"+name};
  auto bytes=read(root/name);
  return Response{d.append(bytes.data(),bytes.size())?200u:400u,{}};
 };
 Job job;
 CHECK(job.download(p,get,key)==zip&&calls==6);
 calls=0;CHECK(job.download(p,get,other).empty()&&calls==4);
 Transfer t;
 CHECK(fetchAsset(p.payload,t,true,[](auto&,Download&){return Response{302,L"https://example.org/file"};}).empty());
 CHECK(fetchAsset(p.payload,t,true,[](auto&,Download& d){d.append("a",1);d.transfer.cancel=true;return Response{d.append("b",1)?200u:400u,{}};}).empty());
 CHECK(t.cancel);
 auto ini=(root/"settings.ini").native();
 CHECK(!skipped(ini,"9")&&skipped(ini,"9",true)&&skipped(ini,"9")&&!skipped(ini,"10"));
 Lock first,second;CHECK(first.acquire(root)&&!second.acquire(root));
 auto live=root/"live";fs::create_directory(live);
 auto exe=live/"Fixmere.exe";
 CHECK(install_plan::writeNew(exe.native(),"old")&&install_plan::writeNew((live/"notes.txt").native(),"user"));
 if(!writable(live)){
  auto error=GetLastError();
  secure_launch::DirectoryChain chain;
  std::wcerr<<L"Access error "<<error<<L" at "<<live<<L" chain "<<chain.open(live.native())<<L" "<<GetLastError()<<L"\n";
  for(auto part=live;!part.empty();part=part.parent_path()){
   auto h=secure_launch::DirectoryChain::openDirectory(part.native(),FILE_TRAVERSE);
   if(!h)std::wcerr<<L"Blocked "<<part<<L" "<<GetLastError()<<L"\n";
   if(part==part.root_path())break;
  }
  return 1;
 }
 CHECK(detect(L"pe",Mode::Packed,exe,true).mode==Mode::Page&&detect(L"suite",Mode::Packed,exe,false).mode==Mode::Page);
 CHECK(package(Mode::Setup,"9")=="Fixmere-Setup-9.exe"&&package(Mode::Plain,"9")=="Fixmere-Portable-Plain-9.zip");
 auto installed=detect(L"setup",Mode::Setup,live/"Apps/Legacy/X64/FixmereHome.exe",true);
 CHECK(installed.mode==Mode::Setup);
 CHECK(setup(root/"fake-setup.exe",installed,[](const fs::path& file,std::wstring args){
  return read(file)=="setup"&&args==L"--quiet --root \""+(file.parent_path()/"live").native()+L"\"";
 }));
 const auto manager=live/"File Manager.exe";
 CHECK(install_plan::writeNew(manager.native(),"old files"));
 for(bool packed:{true,false}){
  const auto managerBefore=read(manager);
  auto target=detect(packed?L"suite":L"plain",packed?Mode::Packed:Mode::Plain,exe,true);
  CHECK(target.mode==(packed?Mode::Packed:Mode::Plain));
  auto stage=root/(packed?"packed":"plain");
  CHECK(extract(root/"Fixmere-Suite-9.zip",stage,target.mode));
  CHECK(fs::exists(stage/"Apps/file.txt")==!packed);
  auto before=read(exe);
  if(packed){fs::create_directory(root/"alone");Transaction alone;CHECK(alone.stage(stage,root/"alone",target.mode)&&alone.changes.size()==1);}
  Transaction tx;
  CHECK(tx.stage(stage,live,target.mode));
  bool attempted=false;
  CHECK(!tx.apply(target,[&](auto&){attempted=true;return false;}));
  CHECK(attempted);
  CHECK(tx.rollback()&&read(exe)==before&&read(manager)==managerBefore&&read(live/"notes.txt")=="user"&&!fs::exists(live/"Apps/file.txt"));
  Transaction ok;
  CHECK(ok.stage(stage,live,target.mode));
  bool launched=false;
  if(!ok.apply(target,[&](auto& image){launched=true;return read(image)=="new"&&fs::exists(image.parent_path()/"Fixmere.old.exe");})){
   std::cerr<<"Launch error "<<GetLastError()<<" packed "<<packed<<" launched "<<launched<<"\n";
   for(auto& item:ok.changes)std::wcerr<<item.live<<L" saved "<<item.saved<<L" put "<<item.put<<L"\n";
   return 1;
  }
  CHECK(!fs::exists(live/"Fixmere.old.exe")&&read(exe)=="new"&&read(manager)=="suite files"&&!fs::exists(live/"File Manager.exe.fixmere-old")&&read(live/"notes.txt")=="user");
  CHECK(fs::exists(live/"Apps/file.txt")==!packed);
 }
 {
  auto stage=root/"files";
  CHECK(extract(root/"Fixmere-File-Manager-9.zip",stage,Mode::Files));
  CHECK(!fs::exists(stage/"Fixmere.exe"));
  const auto& files=manager;
  auto target=detect(L"filemanager",Mode::Files,files,true);
  Transaction tx;
  CHECK(tx.stage(stage,live,Mode::Files));
  CHECK(tx.apply(target,[](auto& path){return read(path)=="new files";}));
  CHECK(read(exe)=="new"&&read(files)=="new files"&&read(live/"notes.txt")=="user");
 }
 auto backup=live/"Fixmere.old.exe";
 CHECK(install_plan::writeNew(backup.native(),"unrelated"));
 auto id=backupId(backup);
 CHECK(id.size()==32);
 retire(backup,Bytes(32,'x'));
 CHECK(read(backup)=="unrelated");
 Transaction blocked;
 CHECK(!blocked.stage(root/"packed",live,Mode::Packed));
 retire(backup,id);
 CHECK(!fs::exists(backup));
 {
  // Power lost part-way through an update: the next update first puts the original files back.
  fs::remove(live/"Apps/file.txt");
  auto target=detect(L"plain",Mode::Plain,exe,true);
  const auto before=read(exe);
  {
   Transaction cut;
   CHECK(cut.stage(root/"plain",live,Mode::Plain)&&cut.record(live));
   for(auto& c:cut.changes){if(fs::exists(c.live))CHECK(MoveFileW(c.live.c_str(),c.backup.c_str()));CHECK(CopyFileW(c.source.c_str(),c.live.c_str(),TRUE));}
   cut.committed=true; // the process dies here: no rollback runs
  }
  CHECK(fs::exists(live/".fixmere-update-journal")&&fs::exists(live/"Fixmere.old.exe")&&fs::exists(live/"Apps/file.txt"));
  Transaction blocked;
  CHECK(!blocked.stage(root/"plain",live,Mode::Plain));
  CHECK(Transaction::recover(live));
  CHECK(read(exe)==before&&!fs::exists(live/"Fixmere.old.exe")&&!fs::exists(live/"Apps/file.txt")&&read(live/"notes.txt")=="user");
  CHECK(!fs::exists(live/".fixmere-update-journal")&&Transaction::recover(live));
  Transaction again;
  CHECK(again.stage(root/"plain",live,Mode::Plain));
  CHECK(install_plan::writeNew((live/".fixmere-update-journal").native(),"cut"));
  CHECK(Transaction::recover(live)&&!fs::exists(live/".fixmere-update-journal")); // a journal cut before its first line: nothing had changed
 }
 {
  // The new version had started when the update was stopped: the backups go, the new files stay.
  const auto journal=live/".fixmere-update-journal";
  const auto write=[&](std::wstring text){fs::remove(journal);return install_plan::writeNew(journal.native(),std::string_view(reinterpret_cast<const char*>(text.data()),text.size()*sizeof(wchar_t)));};
  const auto fresh=read(exe);
  bool restored=true;
  CHECK(install_plan::writeNew((live/"Fixmere.old.exe").native(),"previous"));
  CHECK(write(L"Fixmere.exe\tFixmere.old.exe\t1\ndone\n"));
  CHECK(Transaction::recover(live,&restored)&&!restored&&read(exe)==fresh&&!fs::exists(live/"Fixmere.old.exe")&&!fs::exists(journal));
  // One original is gone: say so, and leave the rest as it is.
  CHECK(install_plan::writeNew((live/"b.txt").native(),"new b")&&install_plan::writeNew((live/"b.txt.fixmere-old").native(),"old b"));
  CHECK(write(L"Fixmere.exe\tFixmere.old.exe\t1\nb.txt\tb.txt.fixmere-old\t1\n"));
  CHECK(!Transaction::recover(live,&restored)&&read(live/"b.txt")=="new b"&&fs::exists(journal));
  // The same list with nothing lost: an update stopped before its second file.
  CHECK(write(L"b.txt\tb.txt.fixmere-old\t1\nFixmere.exe\tFixmere.old.exe\t1\n"));
  CHECK(Transaction::recover(live,&restored)&&restored&&read(live/"b.txt")=="old b"&&read(exe)==fresh);
  // At start: repaired once, and left alone while the updater still holds its lock.
  SetEnvironmentVariableW(L"FIXMERE_OWNER_EXE",exe.c_str());SetEnvironmentVariableW(L"LOCALAPPDATA",(root/"local").c_str());
  CHECK(fs::create_directories(root/"local/Fixmere/updates"));
  CHECK(repairInterrupted(false)==Repair::None);
  CHECK(install_plan::writeNew((live/"b.txt.fixmere-old").native(),"older b"));
  CHECK(write(L"b.txt\tb.txt.fixmere-old\t1\n"));
  {Lock busy;CHECK(busy.acquire(root/"local/Fixmere/updates")&&repairInterrupted(false)==Repair::None&&read(live/"b.txt")=="old b");}
  CHECK(repairInterrupted(false)==Repair::Restored&&read(live/"b.txt")=="older b"&&repairInterrupted(false)==Repair::None);
  CHECK(write(L"b.txt\tb.txt.fixmere-old\t2\n"));
  CHECK(repairInterrupted(false)==Repair::Failed);
  fs::remove(journal);
 }
 {
  // A program that the new version no longer has goes away; the technician's own files stay.
  wchar_t self[MAX_PATH]{};GetModuleFileNameW(nullptr,self,MAX_PATH);
  fs::remove_all(live/"Apps");fs::create_directories(live/"Apps/Old");
  CHECK(fs::copy_file(self,live/"Apps/Old/Mine.exe"));
  CHECK(!ownProgram(live/"Apps/Old/Mine.exe"));
  CHECK(stampProgram(live/"Apps/Old/Retired.exe"));
  CHECK(ownProgram(live/"Apps/Old/Retired.exe"));
  auto target=detect(L"plain",Mode::Plain,exe,true);
  for(bool works:{false,true}){
   Transaction tx;
   CHECK(tx.stage(root/"plain",live,Mode::Plain)&&tx.apply(target,[&](auto&){return works;})==works);
   if(!works)CHECK(tx.rollback());
   CHECK(fs::exists(live/"Apps/Old/Retired.exe")==!works&&fs::exists(live/"Apps/Old/Mine.exe")&&!fs::exists(live/"Apps/Old/Retired.exe.fixmere-old"));
  }
 }
 puts("PASS: update trust, downloads, modes, transactions and paging text");
}
