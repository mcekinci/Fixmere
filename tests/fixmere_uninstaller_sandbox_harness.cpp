// Windows Sandbox only: drives Fixmere Uninstaller's live code on a made-up program that guest-fixmere_uninstaller.ps1 installed.
// Uninstall -> leftover scan -> delete (all offered items ticked) -> check gone -> restore from history -> check back.
// Never run on a real PC: it uninstalls and deletes. It refuses to run unless the guest marker file exists.
#define NOMINMAX
#include "../src/fixmere_uninstaller_live.hpp"
#include <propkey.h>
#include <cstdio>
#include <fstream>
static FILE* out=nullptr;static int failures=0;
static void line(const std::wstring& s){fwprintf(out,L"%ls\n",s.c_str());fflush(out);}
static void check(bool ok,const wchar_t* what){line(std::wstring(ok?L"PASS: ":L"FAIL: ")+what);if(!ok)++failures;}
static bool exists(const std::wstring& p){return GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES;}
static bool keyExists(HKEY root,const wchar_t* path,REGSAM view=0){HKEY k=nullptr;const bool ok=RegOpenKeyExW(root,path,0,KEY_READ|view,&k)==ERROR_SUCCESS;if(k)RegCloseKey(k);return ok;}
static bool runValue(){HKEY k=nullptr;if(RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,KEY_READ,&k)!=ERROR_SUCCESS)return false;const bool ok=RegQueryValueExW(k,L"TestWidget",nullptr,nullptr,nullptr,nullptr)==ERROR_SUCCESS;RegCloseKey(k);return ok;}
static std::wstring env(const wchar_t* n){wchar_t b[MAX_PATH]{};GetEnvironmentVariableW(n,b,MAX_PATH);return b;}
struct State {bool folder,data,hklm,hkcu,appData,programData,run,shortcut,other;};
static State look(const std::wstring& pf){
 return {exists(pf+L"\\Fixmere Test Co\\Test Widget"),exists(pf+L"\\Fixmere Test Co\\Test Widget\\data.txt"),
  keyExists(HKEY_LOCAL_MACHINE,L"Software\\Fixmere Test Co\\Test Widget",KEY_WOW64_64KEY),keyExists(HKEY_CURRENT_USER,L"Software\\Fixmere Test Co\\Test Widget"),
  exists(env(L"APPDATA")+L"\\Fixmere Test Co\\Test Widget\\settings.ini"),exists(env(L"ProgramData")+L"\\Fixmere Test Co\\Test Widget\\cache.bin"),
  runValue(),exists(env(L"PUBLIC")+L"\\Desktop\\Test Widget.lnk"),exists(pf+L"\\Fixmere Test Co\\Other Product\\other.txt")};
}
static void show(const wchar_t* when,const State& s){wchar_t b[400];swprintf_s(b,L"%ls: folder=%d data=%d hklm=%d hkcu=%d appdata=%d programdata=%d run=%d shortcut=%d other=%d",when,s.folder,s.data,s.hklm,s.hkcu,s.appData,s.programData,s.run,s.shortcut,s.other);line(b);}

static void dumpRecycleBin() {
    using namespace fixmere_uninstaller_journal::detail;
    ComPtr<IEnumShellItems> contents;
    HRESULT status = recycleContents(contents);
    line(L"Recycle Bin contents after restore failure:");
    if (status != S_OK || !contents) {
        line(L"  Could not enumerate the Recycle Bin (HRESULT " + std::to_wstring(status) + L").");
        return;
    }
    const PROPERTYKEY deletedFrom{FMTID_Displaced, PID_DISPLACED_FROM};
    ComPtr<IShellItem> item;
    unsigned count = 0;
    while ((status = contents->Next(1, item.ReleaseAndGetAddressOf(), nullptr)) == S_OK && item) {
        ++count;
        auto name = shellName(item.Get(), SIGDN_NORMALDISPLAY);
        const auto parsing = shellName(item.Get(), SIGDN_DESKTOPABSOLUTEPARSING);
        ComPtr<IShellItem2> properties;
        PWSTR parent = nullptr;
        PWSTR extension = nullptr;
        if (SUCCEEDED(item.As(&properties))) {
            properties->GetString(deletedFrom, &parent);
            properties->GetString(PKEY_FileExtension, &extension);
        }
        if (extension && !name.empty()) {
            const std::wstring suffix(extension);
            if (suffix.size() > name.size() || !equal(name.substr(name.size() - suffix.size()), suffix))
                name += suffix;
        }
        const auto original = parent && *parent ? (std::filesystem::path(parent) / name).wstring() : L"<unavailable>";
        line(L"  name=" + name + L" original=" + original + L" parsing=" + parsing);
        CoTaskMemFree(extension);
        CoTaskMemFree(parent);
    }
    if (FAILED(status)) line(L"  Enumeration failed (HRESULT " + std::to_wstring(status) + L").");
    else if (!count) line(L"  (empty)");
}

// Store mode: removes one removable, non-system Store app of the guest account; Store apps get no leftover scan and no History entry.
static int storeRun(){
 const auto before=fixmere_uninstaller_live::storeApps();const fixmere_uninstaller::Program* target=nullptr;
 for(const auto& p:before){line(std::wstring(p.systemComponent?L"  system ":L"  app    ")+p.name+L" | "+p.key);if(!target&&!p.systemComponent)target=&p;}
 if(!target){line(L"BLOCKED: no removable Store app in this guest.");line(L"RESULT: BLOCKED");fclose(out);return 5;}
 const auto program=*target;line(L"Target: "+program.name+L" "+program.key);
 check(fixmere_uninstaller_live::storeAccount().canRemove(),L"Store removal is allowed for the desktop account");
 const auto cmd=fixmere_uninstaller_live::command(program,true);line(L"Command: "+cmd.executable+L" "+cmd.arguments);
 check(fixmere_uninstaller_live::available(cmd),L"the Store removal command is available");
 bool completed=false;line(L"Uninstaller: "+fixmere_uninstaller_live::runUninstaller(cmd,completed));check(completed,L"Remove-AppxPackage completed");
 bool still=false;for(const auto& p:fixmere_uninstaller_live::storeApps())if(p.key==program.key)still=true;
 check(!still,L"the Store app is gone for this account");
 check(fixmere_uninstaller_live::scan({program},fixmere_uninstaller_live::programs()).empty(),L"no leftover scan is offered for a Store app");
 line(failures?L"RESULT: FAIL ("+std::to_wstring(failures)+L")":std::wstring(L"RESULT: PASS"));fclose(out);CoUninitialize();return failures?1:0;}

// MSI product (built in the guest by make-msi.ps1): Fixmere Uninstaller must hand it to msiexec /X with the product code and wait.
// No-location mode: "Fixmere Note Keeper" records no InstallLocation; its folder is found from the icon path, and
// its Start Menu folder and Documents folder are offered too. Nothing of these is ticked except the shortcut.
static int nolocRun(){
 const auto pf=env(L"ProgramW6432").empty()?env(L"ProgramFiles"):env(L"ProgramW6432");
 const auto folder=pf+L"\\Fixmere Note Keeper";
 wchar_t docs[MAX_PATH]{},menu[MAX_PATH]{};SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,0,docs);SHGetFolderPathW(nullptr,CSIDL_PROGRAMS,nullptr,0,menu);
 const std::wstring documents=std::wstring(docs)+L"\\Fixmere Note Keeper",startMenu=std::wstring(menu)+L"\\Fixmere Note Keeper";
 const fixmere_uninstaller::Program* target=nullptr;auto inventory=fixmere_uninstaller_live::programs();
 for(const auto& p:inventory)if(p.name==L"Fixmere Note Keeper")target=&p;
 check(target!=nullptr,L"the no-location program is in the inventory");if(!target){fclose(out);return 1;}
 const auto program=*target;line(L"Location="+program.location+(program.locationGuessed?L" (guessed)":L""));
 check(program.locationGuessed&&fixmere_uninstaller::lower(program.location)==fixmere_uninstaller::lower(folder),L"the install folder is found from the icon path");
 bool completed=false;line(L"Uninstaller: "+fixmere_uninstaller_live::runUninstaller(fixmere_uninstaller_live::command(program,true),completed));check(completed,L"the uninstaller completed");
 const auto matches=fixmere_uninstaller_live::scan({program},fixmere_uninstaller_live::programs());
 int install=-1,menuFolder=-1,docsFolder=-1,shortcut=-1;
 for(const auto& m:matches){line(std::wstring(m.checked?L"  [x] ":L"  [ ] ")+m.item.path+L"  <- "+m.reason);const auto p=fixmere_uninstaller::lower(m.item.path);
  if(p==fixmere_uninstaller::lower(folder))install=m.checked;if(p==fixmere_uninstaller::lower(startMenu))menuFolder=m.checked;
  if(p==fixmere_uninstaller::lower(documents))docsFolder=m.checked;if(p.find(L"note keeper.lnk")!=std::wstring::npos)shortcut=m.checked;
  if(p==fixmere_uninstaller::lower(documents))check(m.reason.find(L"in Documents")!=std::wstring::npos,L"the Documents folder carries the own-files note");}
 check(install==0,L"the guessed install folder is offered, not ticked");check(menuFolder==0,L"the Start Menu folder is offered, not ticked");
 check(docsFolder==0,L"the Documents folder is offered, not ticked");check(shortcut==1,L"the Start Menu shortcut is ticked");
 auto ticked=matches;for(auto& m:ticked)m.checked=true;
 const auto applied=fixmere_uninstaller_live::apply(ticked,{program});for(const auto& l:applied.lines)line(L"  apply: "+l);
 check(!exists(folder)&&!exists(startMenu)&&!exists(documents),L"every offered folder is gone once ticked");
 check(applied.failed==0,L"a shortcut inside a removed folder goes with it, no failure line");
 line(failures?L"RESULT: FAIL ("+std::to_wstring(failures)+L")":std::wstring(L"RESULT: PASS"));fclose(out);CoUninitialize();return failures?1:0;}

static int msiRun(){
 const fixmere_uninstaller::Program* target=nullptr;const auto before=fixmere_uninstaller_live::programs();
 for(const auto& p:before)if(p.name==L"Fixmere Test MSI")target=&p;
 check(target!=nullptr,L"the MSI product is in the inventory");if(!target){fclose(out);return 1;}
 const auto program=*target;line(L"Uninstall="+program.uninstall+L" Code="+program.productCode);
 const auto cmd=fixmere_uninstaller_live::command(program,true);line(L"Command: "+cmd.executable+L" "+cmd.arguments);
 const auto args=fixmere_uninstaller::lower(cmd.arguments);
 check(cmd.msi&&fixmere_uninstaller::lower(cmd.executable)==fixmere_uninstaller::lower(fixmere_uninstaller_live::systemExe(L"msiexec.exe")),L"the command is the system msiexec");
 check(args.find(L"/x ")==0&&args.find(L"/norestart")!=std::wstring::npos,L"the command is /X with /norestart");
 check(program.quietUninstall.empty()&&args.find(L"/qn")!=std::wstring::npos,L"an MSI entry without a quiet command runs with /qn");
 bool ready=false;line(L"Restore point: "+fixmere_uninstaller_live::restorePoint(ready)+(ready?L" (ready)":L" (not ready)"));
 {bool kept=false,recent=false;fixmere_uninstaller_live::restorePoint(kept,&recent);line(L"Second point the same day: "+std::wstring(recent?L"kept, asks first":kept?L"made":L"none")+L"; newest: "+fixmere_uninstaller_live::latestRestorePoint());check(!(recent&&kept),L"a kept restore point is never taken as ready without asking");}
 bool completed=false;line(L"Uninstaller: "+fixmere_uninstaller_live::runUninstaller(cmd,completed));check(completed,L"msiexec completed and Fixmere Uninstaller waited for it");
 bool still=false;for(const auto& p:fixmere_uninstaller_live::programs())if(p.name==program.name)still=true;
 check(!still,L"the MSI product is gone from the inventory");
 const auto pf=env(L"ProgramW6432").empty()?env(L"ProgramFiles"):env(L"ProgramW6432");
 check(!exists(pf+L"\\Fixmere Test Co\\Test MSI"),L"the MSI install folder is gone");
 check(!keyExists(HKEY_LOCAL_MACHINE,L"Software\\Fixmere Test Co\\Test MSI",KEY_WOW64_64KEY),L"the MSI registry key is gone");
 line(failures?L"RESULT: FAIL ("+std::to_wstring(failures)+L")":std::wstring(L"RESULT: PASS"));fclose(out);CoUninitialize();return failures?1:0;}

// A real uninstaller process that exits 3010: reported as restart-required (the batch stops), never as completed.
static int restartRun(){
 fixmere_uninstaller::Command cmd;cmd.executable=fixmere_uninstaller_live::systemExe(L"cmd.exe");cmd.arguments=L"/c exit 3010";
 bool completed=true;const auto ran=fixmere_uninstaller_live::runUninstaller(cmd,completed);line(L"Uninstaller: "+ran);
 check(!completed&&fixmere_uninstaller_live::restartPending(ran),L"exit 3010 is reported as restart-required, not completed");
 line(failures?L"RESULT: FAIL ("+std::to_wstring(failures)+L")":std::wstring(L"RESULT: PASS"));fclose(out);CoUninitialize();return failures?1:0;}

int wmain(int argc,wchar_t** argv){
 if(argc<2)return 2;out=_wfopen(argv[1],L"w, ccs=UTF-8");if(!out)return 3;
 if(!exists(L"C:\\FixmereInput\\sandbox-guest.txt")||_wcsicmp(env(L"USERNAME").c_str(),L"WDAGUtilityAccount")){line(L"Refused: not the Fixmere Sandbox guest.");fclose(out);return 4;}
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
 if(argc>2&&!_wcsicmp(argv[2],L"store"))return storeRun();
 if(argc>2&&!_wcsicmp(argv[2],L"msi"))return msiRun();
 if(argc>2&&!_wcsicmp(argv[2],L"noloc"))return nolocRun();
 if(argc>2&&!_wcsicmp(argv[2],L"restart"))return restartRun();
 const auto pf=env(L"ProgramW6432").empty()?env(L"ProgramFiles"):env(L"ProgramW6432");
 show(L"Installed",look(pf));
 auto inventory=fixmere_uninstaller_live::programs();const fixmere_uninstaller::Program* target=nullptr;bool otherListed=false;
 for(const auto& p:inventory){if(p.name==L"Fixmere Test Widget")target=&p;if(p.name==L"Fixmere Other Product")otherListed=true;}
 check(target!=nullptr,L"the test program is in the inventory");check(otherListed,L"the other product of the same publisher is in the inventory");
 for(const auto& p:inventory){if(p.name==L"Fixmere Gone Tool")check(p.uninstallerMissing&&fixmere_uninstaller::judge(p,fixmere_uninstaller::signalsFor(p,{},inventory)).level==fixmere_uninstaller::Level::Unwanted,L"the broken entry is flagged");
  if(p.name==L"Fixmere Other Product")check(!p.uninstallerMissing,L"an entry with a working uninstaller is not broken");}
 {const auto f=fixmere_uninstaller_live::facts();line(L"Facts: today="+std::to_wstring(f.today)+L" setup="+std::to_wstring(f.setupDay)+L" provisioned="+std::to_wstring(f.provisioned.size())+
   L" opened="+std::to_wstring(f.opened.size())+L" antivirus="+std::to_wstring(f.antivirus.size())+L" languages="+std::to_wstring(f.languages.size()));
  check(f.today>0&&f.setupDay>0&&f.setupDay<=f.today&&!f.languages.empty(),L"the facts read in the guest are sane");}
 if(!target){fclose(out);return 1;}
 const auto program=*target;line(L"Publisher="+program.publisher+L" Version="+program.version+L" Location="+program.location+L" Quiet="+program.quietUninstall);
 const auto cmd=fixmere_uninstaller_live::command(program,true);line(L"Command: "+cmd.executable+L" "+cmd.arguments);
 check(fixmere_uninstaller_live::available(cmd),L"the uninstall command is available");
 bool completed=false;const auto ran=fixmere_uninstaller_live::runUninstaller(cmd,completed);line(L"Uninstaller: "+ran);check(completed,L"the uninstaller completed and Fixmere Uninstaller waited for it");
 show(L"After uninstaller",look(pf));
 const auto matches=fixmere_uninstaller_live::scan({program},fixmere_uninstaller_live::programs());
 bool publisherRoot=false,otherFolder=false,installChecked=false;
 for(const auto& m:matches){line(std::wstring(m.checked?L"  [x] ":L"  [ ] ")+m.item.path+L"  <- "+m.reason);const auto p=fixmere_uninstaller::lower(m.item.path);
  if(p==fixmere_uninstaller::lower(program.location))installChecked=m.checked;
  if(p==fixmere_uninstaller::lower(pf+L"\\Fixmere Test Co"))publisherRoot=true;if(p.find(L"other product")!=std::wstring::npos)otherFolder=true;}
 check(!matches.empty(),L"leftovers were found");check(!publisherRoot,L"the shared publisher folder is not offered");check(!otherFolder,L"the other product's folder is not offered");
 check(installChecked,L"the registered install folder starts checked");
 auto ticked=matches;for(auto& m:ticked)if(!m.item.protectedItem)m.checked=true;
 const auto applied=fixmere_uninstaller_live::apply(ticked,{program});for(const auto& l:applied.lines)line(L"  apply: "+l);
 line(L"Applied: "+std::to_wstring(applied.succeeded)+L" succeeded, "+std::to_wstring(applied.failed)+L" failed, journal "+applied.location);
 const auto gone=look(pf);show(L"After cleanup",gone);
 check(!gone.folder&&!gone.hklm&&!gone.hkcu&&!gone.appData&&!gone.programData&&!gone.run&&!gone.shortcut,L"every leftover is gone");check(gone.other,L"the other product is untouched");
 const auto history=fixmere_uninstaller_journal::history();check(!history.empty(),L"the cleanup is in History");
 if(!history.empty()){const auto restored=fixmere_uninstaller_journal::restore(history.front());for(const auto& l:restored.lines)line(L"  restore: "+l);
  line(L"Restored: "+std::to_wstring(restored.succeeded)+L" succeeded, "+std::to_wstring(restored.failed)+L" failed");
  const auto back=look(pf);show(L"After restore",back);
  const bool allBack=back.data&&back.hklm&&back.hkcu&&back.appData&&back.programData&&back.run&&back.shortcut;
  check(restored.failed==0&&allBack,L"every removed leftover is back");
  if(restored.failed||!allBack)dumpRecycleBin();}
 line(failures?L"RESULT: FAIL ("+std::to_wstring(failures)+L")":std::wstring(L"RESULT: PASS"));fclose(out);CoUninitialize();return failures?1:0;
}
