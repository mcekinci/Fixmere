#define UNICODE
#define _UNICODE
#include <windows.h>
#include <sddl.h>
// Exercise the shared uninstall path without touching HKCU.
#define RegDeleteTreeW(...) LSTATUS(ERROR_SUCCESS)
#include "../src/fixmere_local.hpp"
#undef RegDeleteTreeW
#include "../src/drive_health_history.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
namespace fs=std::filesystem;
using namespace drive_health_history;
int main(){
 auto base=fs::temp_directory_path()/(L"DH9-"+to_wstring(GetCurrentProcessId())+L"-"+to_wstring(GetTickCount64()));
 assert(fs::create_directory(base)&&SetEnvironmentVariableW(L"LOCALAPPDATA",base.c_str()));
 auto folder=base/L"Fixmere"/L"DriveHealth",file=folder/L"history-v1.dat",tmp=folder/L"history-v1.tmp";
 Time t=now()-30*day;
 auto load=[&](){
  Store s;fixmere_local::HealthFiles f;
  assert(f.open(false)&&s.load(f,now()));return s;
 };
 auto bytes=[&](){std::ifstream f(file,std::ios::binary);return std::string(std::istreambuf_iterator<char>(f),{});};
 auto put=[&](const std::string& b){std::ofstream f(file,std::ios::binary);f.write(b.data(),b.size());assert(f);};
 Drive d{L"Disk 2",L"Demo SSD",L"SECRET-A98765",L"RAID",L"1 TB",L"X:\\PRIVATE-MOUNT"};
 auto& v=d.health;
 v.critical=0;v.used=108;v.celsius=38;v.spare=99;v.hours=4120;v.mediaErrors=2;v.level=2;
 auto other=d;other.name=L"Disk 5";other.mounts=L"Y:";other.bus=L"USB";
 other.serial=L" secret-a98765 ";other.model=L" demo ssd ";
 assert(identity(other)==identity(d));
 other.serial=L"SECRET-A98766";assert(identity(other)!=identity(d));
 for(auto s:{L"",L"   ",L"0000-0000",L"Unknown",L"To be filled by O.E.M.",L"N/A",L"FFFF"}){
  other.serial=s;assert(identity(other).empty());
 }
 std::vector<Drive> a{d},dup{d,d};
 Visit first;
 first.update(a,true,t);
 assert(a[0].since==inPE&&!fs::exists(folder));
 first.update(dup,false,t);
 assert(!fs::exists(file)&&dup[0].since==dup[1].since);
 first.update(a,false,t);assert(load().rows.size()==1&&a[0].since.find(L"First")==0);
 auto disk=bytes();
 auto store=load();
 for(auto s:{d.model,d.serial,d.mounts}){
  std::string ascii;for(auto ch:s)ascii+=char(ch);assert(disk.find(ascii)==disk.npos);
  assert(disk.find(std::string((const char*)s.data(),s.size()*2))==disk.npos);
 }
 assert(store.rows[0].source==2&&store.rows[0].used==108&&store.rows[0].flags==31);
 Digest digest{};assert(key(store.header.salt,identity(d),digest)&&digest==store.rows[0].id);
 auto report=drive_health::reportText(a,true,L"test");
 assert(report.find(d.serial)==report.npos&&report.find(d.mounts)==report.npos);
 wstring hex;for(auto b:digest){wchar_t pair[3];swprintf_s(pair,L"%02x",unsigned(b));hex+=pair;}
 assert(report.find(hex)==report.npos);
 first.update(a,false,t+1);assert(load().rows.size()==1&&a[0].changes.empty());
 std::vector<Drive> failed{d};failed[0].health={};first.update(failed,false,t+2);
 std::vector<Drive> empty;first.update(empty,false,t+2);
 assert(load().rows[0].time==t+1);
 Visit second,third;second.start(t+day);third.start(t+day);
 a[0].name=L"Disk 23";a[0].mounts=L"Y:";a[0].health.mediaErrors=9;
 a[0].health.used+=3;a[0].health.celsius+=6;a[0].health.hours+=248;a[0].health.spare-=2;
 auto b=a;b[0].health.mediaErrors=10;
 std::thread parallel([&]{third.update(b,false,t+day);});
 second.update(a,false,t+day);parallel.join();
 assert(load().rows.size()==3&&b[0].changes.find(L"8 new")==0);
 second.update(a,false,t+2*day);
 assert(load().rows.size()==3&&a[0].changes==L"7 new media errors    248 more power-on hours");
 assert(a[0].trend==L"Wear +3 points    Spare -2 points    Temperature +6 \u00B0C");
 auto r=reading(d,t,1),q=r;q.hours=LLONG_MAX;q.errors=1;
 Drive c;compare(c,r,q);assert(c.changes.empty()&&!c.notice.empty());
 c={};q.errors=LLONG_MAX;compare(c,r,q);assert(c.changes.empty()&&c.notice.find(L"limit")!=wstring::npos);
 c={};q.source=1;compare(c,r,q);assert(c.changes.empty()&&c.since.find(L"source")!=wstring::npos);
 c={};q=r;q.hours=q.errors=q.temp=q.used=q.spare=-1;compare(c,r,q);assert(c.trend.empty()&&c.changes.empty());
 c={};c.health.pending=20;c.health.reallocated=10;assert(!reading(c,t,1).flags);
 q=store.rows.front();q.time=now()+day;assert(!q.valid(now()));q.time=t;q.flags=0;assert(!q.valid(t));
 q.flags=31;q.spare=101;assert(!q.valid(t));q.spare=99;q.source=1;assert(!q.valid(t));
 disk=bytes();
 for(auto bad:{disk.substr(0,disk.size()-1),std::string(maxBytes+1,'x'),std::string("broken"),disk,disk}){
  static int index=0;++index;
  if(index==4)bad[4]=2;
  if(index==5)bad[25]^=1;
  put(bad);Visit x;x.update(a,false,t+3*day);assert(bytes()==bad&&a[0].since==unavailable);
 }
 put(disk);
 {
  fixmere_local::HealthFiles lock;
  assert(lock.open(false));
  second.update(a,false,t+3*day);assert(bytes()==disk&&a[0].since==unavailable);
 }
 auto damaged=disk;damaged.back()^=1;put(damaged);assert(load().rows.size()==2);
 put(disk);
 std::ofstream(tmp)<<"interrupted";
 assert(SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_READONLY));
 second.update(a,false,t+3*day);assert(bytes()==disk&&!fs::exists(tmp));
 assert(SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_NORMAL));
 assert(fs::create_directory(tmp));second.update(a,false,t+3*day);assert(bytes()==disk);
 assert(RemoveDirectoryW(tmp.c_str()));
 // The directory cannot accept the lock name.
 auto lockName=folder/L"history.lock";
 assert(fs::create_directory(lockName));second.update(a,false,t+3*day);
 assert(a[0].since==unavailable&&bytes()==disk&&RemoveDirectoryW(lockName.c_str()));
 assert(fixmere_local::clearHealth()&&!fs::exists(file));
 second.update(a,false,t+4*day);assert(a[0].changes.empty()&&load().header.salt!=store.header.salt);
 for(int i=0;i<19;++i){Visit x;x.update(a,false,t+5*day+i);}
 assert(load().rows.size()==16&&load().rows.back().time==t+5*day+3);
 std::vector<Drive> many;
 for(int i=0;i<128;++i){many.push_back(d);many.back().serial+=to_wstring(i);}
 Visit bulk;bulk.update(many,false,t+6*day);
 assert(load().rows.size()==128&&fs::file_size(file)<=maxBytes);
 store=load();store.prune(t+371*day);assert(store.rows.size()==128);
 store.prune(t+371*day+1);assert(store.rows.empty());
 std::ofstream(base/L"Fixmere"/L"keep.txt")<<"unrelated";
 std::ofstream(base/L"Fixmere"/L"settings.ini")<<"fixture";
 const auto previous=base/L"Waymark";
 assert(fs::create_directories(previous/L"DriveHealth"));
 std::ofstream(previous/L"DriveHealth"/L"history-v1.dat")<<"previous history";
 std::ofstream(previous/L"settings.ini")<<"previous settings";
 std::ofstream(previous/L"keep.txt")<<"previous unrelated";
 assert(fixmere_local::removeSettings());
 assert(!fs::exists(file)&&!fs::exists(base/L"Fixmere"/L"settings.ini")&&fs::exists(base/L"Fixmere"/L"keep.txt"));
 assert(!fs::exists(previous/L"DriveHealth"/L"history-v1.dat")&&!fs::exists(previous/L"settings.ini")&&
        fs::exists(previous/L"keep.txt"));
 // Only this new fixture directory denies file creation. Its owner retains delete access.
 PSECURITY_DESCRIPTOR sd=nullptr;
 assert(ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(D;;0x2;;;WD)(A;;FA;;;WD)",SDDL_REVISION_1,&sd,nullptr));
 SECURITY_ATTRIBUTES sa{sizeof(sa),sd,FALSE};
 assert(CreateDirectoryW(folder.c_str(),&sa));LocalFree(sd);
 Visit denied;denied.update(a,false,t);
 assert(a[0].since==unavailable&&!fs::exists(file)&&RemoveDirectoryW(folder.c_str()));
 assert(SetEnvironmentVariableW(L"LOCALAPPDATA",nullptr));
 Visit blocked;blocked.update(a,false,t);assert(a[0].since==unavailable);
 assert(SetEnvironmentVariableW(L"LOCALAPPDATA",base.c_str()));
 std::ofstream(folder)<<"unusable";
 blocked.update(a,false,t);assert(a[0].since==unavailable);
 std::cout<<"PASS drive health history\n";
}
