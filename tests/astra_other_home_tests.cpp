#define WINDOWS_FIXES_INERT
#include "../src/job_findings.hpp"
#include <commdlg.h>
#include "bench_state_fixture.hpp"

static bool savePickerShown=false;
static BOOL WINAPI pickReport(LPOPENFILENAMEW){savePickerShown=true;return FALSE;}
#define GetSaveFileNameW pickReport
#include "../src/home_status.hpp"
#undef GetSaveFileNameW
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs=std::filesystem;
int main(){
 int failures=0;
 const auto check=[&](bool ok,const char* message){if(!ok){std::puts(message);++failures;}};
 fixes::fake::reset();
 home_status::Figures before,after;
 home_status::countFixmereRepair(before);
 fixes::fake::outputs().push_back({L"/enum {current}",{{L"safeboot                Minimal\r\n"}}});
 home_status::countFixmereRepair(after);
 check(after.problems==before.problems+1,"Home counts the same dynamic Safe Mode problem as Fixmere Repair");
 {// Home's strip and Fixmere Logs's summary count the same events the same way: one blue screen writes three entries.
  using win_events::Event;const std::int64_t minute=win_events::ticksPerMinute;
  Event power{10*minute,1,41,L"System",L"Microsoft-Windows-Kernel-Power",L""};power.bugcheckCode=L"239";
  Event wer{11*minute,2,1001,L"System",L"BugCheck",L""};Event shutdown{10*minute+1,2,6008,L"System",L"EventLog",L""};
  Event again=power;again.time=30*minute;again.bugcheckCode=L"0";
  Event disk{40*minute,2,7,L"System",L"disk",L"The device, \\Device\\Harddisk2\\DR2, has a bad block."};disk.times=3;
  Event warning{41*minute,3,153,L"System",L"disk",L""};
  Event removed{42*minute,3,157,L"System",L"disk",L"Disk 2 has been surprise removed."};Event other{43*minute,3,10016,L"System",L"Microsoft-Windows-DistributedCOM",L""};
  const std::vector<Event> events{power,wer,shutdown,again,disk,warning,removed,other};
  home_status::Figures f;home_status::countEvents(f,events);
  const auto log=win_events::summary(events,7);
  check(f.crashes==1&&f.restarts==1&&log.find(L"1 blue screen  \x00B7  1 unexpected restart")==0,"Home and Fixmere Logs count one blue screen and one unexpected restart");
  std::size_t found=0;for(const auto& finding:win_events::findings(events))if(finding.action==win_events::Action::DriveHealth)found+=finding.times;
  check(f.storage==5&&found==5,"Home counts the disk problems Fixmere Logs lists: errors, a retried read and a removed disk");
  check(f.storageDisk.empty(),"a retry that names no disk leaves the disk out");
  home_status::Figures one;home_status::countEvents(one,{disk,removed});check(one.storage==4&&one.storageDisk==L"Disk 2"&&win_events::findings({disk,removed}).size()==1,"one disk is named and listed once, also from a warning");
  home_status::Figures retry;home_status::countEvents(retry,{warning});check(retry.storage==1,"a single retried read is not a clean week");
  home_status::Figures none;home_status::countEvents(none,{});
  check(none.crashes==0&&none.restarts==0&&none.storage==0&&win_events::summary({},7).find(L"no errors or warnings in the last 7 days")!=std::wstring::npos,"an empty week is zero in Home and plain in Fixmere Logs");
  check(home_status::Figures{}.crashes==-1&&home_status::Figures{}.storage==-1,"Home keeps unread counts apart from zero");
 }

 using namespace job_findings;
 const auto scratch=fs::temp_directory_path()/(L"astra-home-"+std::to_wstring(GetCurrentProcessId()));
 fs::create_directories(scratch);
 SetEnvironmentVariableW(L"LOCALAPPDATA",scratch.c_str());
 const auto store=Store::open();
 const auto job=store.newJob(L"Fixture");
 check(!job.id.empty()&&setCurrentJob(job.id),"create fixture job");
 if(job.id.empty())return 1;
 const auto folder=fs::path(store.root())/job.id;
 const auto foreign=fs::path(store.root())/L"personal";
 fs::create_directory(foreign);
 const auto damaged=folder/(std::wstring(32,L'a')+L".json");
 const auto newer=folder/(std::wstring(32,L'b')+L".json");
 const auto expired=folder/(std::wstring(32,L'c')+L".json");
 const auto temporary=folder/(std::wstring(32,L'd')+L".json.fixmere-report-1-2-3");
 const auto note=folder/L"notes.json", personal=foreign/(std::wstring(32,L'e')+L".json");
 Finding valid{job.id,L"",0,L"WDIAG",L"memory",L"info",L"passed",L"Fixture memory result",{}};
 check(Store(store.root()).save(valid)==Saved::Stored,"create the valid finding");
 for(const auto& p:{damaged,expired,temporary,note,personal})std::ofstream(p)<<"fixture";
 std::ofstream(newer)<<"{\"schema\":2}";
 const auto age=fs::file_time_type::clock::now()-std::chrono::hours(24*31);
 for(const auto& p:{expired,temporary,note,personal})fs::last_write_time(p,age);
 store.prune();
 check(!fs::exists(expired)&&!fs::exists(temporary)&&fs::exists(note)&&fs::exists(personal),
       "pruning removes expired owned records only");

 home_findings::Board board;
 home_findings::collect(board);
 check(board.top.size()==1&&home_findings::state(board).find(L"could not be read")!=std::wstring::npos,
       "a mixed board shows its finding and the incomplete warning");
 bool incomplete=false;
 const auto report=home_findings::report(board,false,&incomplete);
 check(incomplete&&report.find(L"Fixture memory result")!=report.npos&&
       report.find(L"1 unreadable or damaged")!=report.npos&&report.find(L"1 newer schema")!=report.npos,
       "the same export includes the valid result and both skip counts");
 int prompts=0;
 home_findings::Host host;
 host.say=[](const std::wstring&){};
 host.confirm=[&](const wchar_t*,const wchar_t*,const wchar_t*){++prompts;return false;};
 home_findings::command(home_findings::CopyId,BN_CLICKED,board,host);
 home_findings::command(home_findings::SaveId,BN_CLICKED,board,host);
 check(prompts==2&&fixture::clipboard.empty()&&!savePickerShown,
       "Copy and Save ask before exporting incomplete results and honor Cancel");
 check(store.clear()&&!fs::exists(damaged)&&!fs::exists(newer)&&!fs::exists(folder/L"job.json")&&
       fs::exists(note)&&fs::exists(personal),"Clear removes only owned files and succeeds with supporting files present");
 const auto recent=folder/(std::wstring(32,L'f')+L".json");
 std::ofstream(recent)<<"fixture";
 fs::last_write_time(note,fs::file_time_type::clock::now()-std::chrono::hours(24*2));
 fs::resize_file(note,capBytes+1);
 store.prune();
 check(fs::exists(recent)&&fs::exists(note),"supporting files do not count against the Findings storage cap");
 fs::remove_all(scratch);
 return failures?1:0;
}
