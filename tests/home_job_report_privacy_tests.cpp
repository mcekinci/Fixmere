#include "../src/job_findings.hpp"
#include <commdlg.h>
#include "bench_state_fixture.hpp"

static std::wstring exportPath;
static bool noReport=false;
static BOOL WINAPI pickReport(LPOPENFILENAMEW dialog){
 if(noReport)return FALSE;
 return wcscpy_s(dialog->lpstrFile,dialog->nMaxFile,exportPath.c_str())==0;
}
static DWORD dialogError=0;
static DWORD WINAPI whyNoDialog(){return dialogError;}
#define GetSaveFileNameW pickReport
#define CommDlgExtendedError whyNoDialog
#include "../src/home_findings.hpp"
#undef GetSaveFileNameW
#undef CommDlgExtendedError

#include <cstdio>
#include <filesystem>
#include <fstream>

int main(){
 namespace fs=std::filesystem;
 const auto scratch=fs::absolute(L"build")/(L"HomeReportReview-"+std::to_wstring(GetCurrentProcessId()));
 fs::create_directory(scratch);
 SetEnvironmentVariableW(L"LOCALAPPDATA",scratch.c_str());
 const auto store=job_findings::Store::open();
 const auto job=store.newJob(L"Ticket #4471: Ada Lovelace ada@" L"fixture.test");
 home_findings::Board board;board.job=job.id;
 home_findings::Host host;host.say=[](const std::wstring&){};
 exportPath=(scratch/L"job-report.txt").wstring();
 home_findings::command(home_findings::CopyId,BN_CLICKED,board,host);
 home_findings::command(home_findings::SaveId,BN_CLICKED,board,host);
 std::wstring said;host.say=[&](const std::wstring& s){said=s;};noReport=true;
 home_findings::command(home_findings::SaveId,BN_CLICKED,board,host);
 const bool cancelled=said.empty();dialogError=CDERR_INITIALIZATION;
 home_findings::command(home_findings::SaveId,BN_CLICKED,board,host);
 const bool explained=said.find(L"Save window could not open")!=std::wstring::npos;
 if(!cancelled||!explained)std::fprintf(stderr,"FAIL: a Save window that cannot open is explained, a cancelled one is not\n");
 std::ifstream file(exportPath,std::ios::binary);
 const std::string bytes((std::istreambuf_iterator<char>(file)),{});
 file.close();
 fs::remove_all(scratch);
 const auto safe=[](const auto& text,const auto* ticket,const auto* name,const auto* email){
  return text.find(ticket)!=text.npos&&text.find(name)==text.npos&&text.find(email)==text.npos;
 };
 const bool copied=safe(fixture::clipboard,L"Ticket #4471",L"Lovelace",L"ada@" L"fixture.test");
 const bool saved=safe(bytes,"Ticket #4471","Lovelace","ada@" "fixture.test");
 if(!copied)std::fprintf(stderr,"FAIL: Home Copy Report must retain the ticket and mask the label's account name and email\n");
 if(!saved)std::fprintf(stderr,"FAIL: Home Save Report must retain the ticket and mask the label's account name and email\n");
 return !job.id.empty()&&copied&&saved&&cancelled&&explained?0:1;
}
