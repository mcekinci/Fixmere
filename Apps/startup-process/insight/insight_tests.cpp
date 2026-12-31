#include "startup_insight.hpp"
#include "../ui/controller.hpp"
#include "../ui/publisher.hpp"
#include "../tasks/startup_delay.hpp"
#include <cstdio>
using namespace startup_insight;
static int failures=0;
#define CHECK(x) do{if(!(x)){std::printf("FAIL %d: %s\n",__LINE__,#x);++failures;}}while(false)
static Kind kind(const wchar_t* name,const wchar_t* program,const wchar_t* publisher=L"",bool unsignedFile=false){Facts f;f.name=name;f.program=program;f.publisher=publisher;f.unsignedFile=unsignedFile;return advise(f).kind;}
int main(){
 // A raw "&" in a path, a cut-off block, a child process and the same program twice
 const std::wstring xml=L"<StartupData>\n<Process Name=\"C:\\A & B\\Tool.exe\" PID=\"10\" StartedInTraceSec=\"5.1\"><CommandLine><![CDATA[x]]></CommandLine><DiskUsage Units=\"bytes\">1048576</DiskUsage><CpuUsage Units=\"us\">200000</CpuUsage><ParentPID>4</ParentPID></Process>"
  L"<Process Name=\"C:\\Cut.exe\" PID=\"11\"><DiskUsage Units=\"bytes\">9</DiskUsage>"
  L"<Process Name=\"C:\\Child.exe\" PID=\"12\"><DiskUsage Units=\"bytes\">3145728</DiskUsage><CpuUsage Units=\"us\">900000</CpuUsage><ParentPID>10</ParentPID></Process>"
  L"<Process Name=\"C:\\Windows\\rundll32.exe\" PID=\"13\"><CpuUsage Units=\"us\">5000000</CpuUsage><ParentPID>12</ParentPID></Process></StartupData>";
 const auto record=parseRecord(xml,77);CHECK(record.processes.size()==3&&record.processes[0].path==L"c:\\a & b\\tool.exe"&&record.processes[1].parent==10);
 const auto use=measured({record},L"C:\\A & B\\TOOL.exe");CHECK(use&&use->when==77&&use->cpuSeconds>6.09&&use->cpuSeconds<6.11&&use->diskBytes==4194304&&effect(*use)==Effect::High);
 CHECK(!measured({record},L"C:\\Windows\\rundll32.exe")&&!measured({record},L"C:\\none.exe")&&!measured({},L"C:\\child.exe")&&!measured({record},L""));
 {Record older=record;older.when=5;Record newer;newer.when=9;const auto found=measured({newer,older},L"c:\\child.exe");CHECK(found&&found->when==5);} // the newest record that has it
 {Record loop;loop.processes={{L"a",1,1,1,2},{L"b",1,1,2,1}};CHECK(measured({loop},L"a")->diskBytes==2);} // two processes naming each other
 CHECK(parseRecord(L"").processes.empty()&&parseRecord(L"<Process Name=\"x").processes.empty()&&parseRecord(std::wstring(maxRecordChars+1,L'x')).processes.empty());
 CHECK(effect({.29,299*1024,0})==Effect::Low&&effect({.3,0,0})==Effect::Medium&&effect({0,300*1024,0})==Effect::Medium&&effect({1,3u*1024*1024,0})==Effect::Medium&&effect({1.01,0,0})==Effect::High);
 CHECK(useText({2.44,63963136,0})==L"2.4 s, 61 MB"&&useText({.04,1024,0})==L"<0.1 s, <0.1 MB"&&decimal(9.96)==L"10");
 // Advice
 CHECK(kind(L"Teams",L"C:\\x\\ms-teams.exe")==Kind::Safe&&kind(L"OneDrive",L"C:\\x\\OneDrive.exe",L"Microsoft Corporation")==Kind::Choice&&kind(L"Something",L"C:\\Program Files\\x\\y.exe",L"Someone")==Kind::None);
 CHECK(kind(L"SecurityHealth",L"C:\\Windows\\System32\\SecurityHealthSystray.exe",L"Microsoft Windows")==Kind::Keep&&kind(L"SecurityHealth",L"C:" L"\\Users\\me\\AppData\\Local\\Temp\\SecurityHealth.exe",L"",true)==Kind::Look&&kind(L"SecurityHealth",L"C:\\x\\a.exe",L"Someone")==Kind::None);
 CHECK(kind(L"RtkAudUService",L"C:\\Windows\\System32\\RtkAudUService64.exe",L"Realtek Semiconductor Corp.")==Kind::Keep&&kind(L"AvastUI.exe",L"C:\\Program Files\\Avast\\AvLaunch.exe",L"Avast Software s.r.o.")==Kind::Keep);
 CHECK(kind(L"AB Download Manager",L"C:" L"\\Users\\me\\AppData\\Local\\ABDownloadManager\\ABDownloadManager.exe",L"",true)==Kind::Safe&&kind(L"thing",L"C:" L"\\Users\\me\\AppData\\Roaming\\thing.exe",L"",true)==Kind::Look&&kind(L"thing",L"C:" L"\\Users\\me\\AppData\\Roaming\\thing.exe",L"Someone")==Kind::None);
 CHECK(kind(L"job",L"C:\\Windows\\System32\\wscript.exe",L"Microsoft Windows")==Kind::Look);
 {Facts f;f.name=L"Web Companion";f.publisher=L"Lavasoft";f.unwanted=L"Often bundled with other downloads";CHECK(advise(f).kind==Kind::Unwanted&&advise(f).reason==f.unwanted);f.publisher=L"McAfee, LLC";CHECK(advise(f).kind==Kind::Keep);f.missing=true;CHECK(advise(f).kind==Kind::Look);}
 CHECK(flagged(Kind::Safe)&&flagged(Kind::Look)&&flagged(Kind::Unwanted)&&!flagged(Kind::Keep)&&!flagged(Kind::Choice)&&!flagged(Kind::None));
 // Start times
 CHECK(eventData(L"<EventData><Data Name='BootTime'>71842</Data><Data Name=\"Name\">a&amp;b.exe</Data><Data Name='Empty'/></EventData>",L"BootTime")==L"71842"&&eventData(L"<Data Name=\"Name\">a&amp;b.exe</Data>",L"Name")==L"a&b.exe"&&eventData(L"<Data Name='Empty'/><Data Name='B'>2</Data>",L"Empty").empty());
 const auto at=[](unsigned d){return 1000*day+d*day;};
 const std::vector<Boot> boots={{at(20),72000},{at(18),71000},{at(16),70000},{at(10),95000},{at(8),92000},{at(6),98000},{at(1),10000}};
 auto h=helped(boots,{at(12),at(12)-day/2,at(2)});CHECK(h.state==Help::State::Faster&&h.beforeMs==95000&&h.afterMs==71000&&helpTitle(h)==L"Starts are about 24 seconds faster"&&h.first==at(12)-day/2);
 CHECK(helped(boots,{}).state==Help::State::NoChange);h=helped(boots,{at(17)});CHECK(h.state==Help::State::Need&&h.after==2&&h.before==3);CHECK(helped({},{at(3)}).state==Help::State::Need);
 CHECK(helped({{at(9),80000},{at(8),80000},{at(7),80000},{at(3),82000},{at(2),82000},{at(1),82000}},{at(5)}).state==Help::State::Same&&helped({{at(9),99000},{at(8),99000},{at(7),99000},{at(3),82000},{at(2),82000},{at(1),82000}},{at(5)}).state==Help::State::Slower);
 // Delayed start: which program a command opens, one task name per entry, and the delay read back
 {const auto exists=[](const std::wstring& p){return p==L"C:\\A B\\t.exe"||p==L"C:\\x.exe"||p==L"C:\\A";};using startup_delay::split;
  auto c=split(L" \"C:\\A B\\t.exe\"  -a \"b c\" ",exists);CHECK(c&&c->program==L"C:\\A B\\t.exe"&&c->arguments==L"-a \"b c\"");c=split(L"C:\\x.exe",exists);CHECK(c&&c->arguments.empty());
  c=split(L"C:\\A B\\t.exe /q",exists);CHECK(c&&c->program==L"C:\\A"&&c->arguments==L"B\\t.exe /q"); /* Windows starts C:\A here as well */
  CHECK(!split(L"",exists)&&!split(L"\"C:\\x.exe",exists)&&!split(L"\"C:\\x.exe\"x",exists)&&!split(L"C:\\none.exe /a",exists)&&!split(L"C:\\x.exe\r\n/a",exists));
  startup_core::RegistryId id{u"",u"Software\\Run",u"My: App*",startup_core::Hive::User,startup_core::View::Native64};auto other=id;other.view=startup_core::View::Native32;const std::wstring me=L"S-1-5-21-1";const auto path=startup_delay::taskPath(id,me);
  CHECK(path.find(L"\\Fixmere\\Delayed start\\My_ App_-")==0&&path!=startup_delay::taskPath(other,me)&&path!=startup_delay::taskPath(id,L"S-1-5-21-2"));other=id;other.machine=u"pc";other.name=u"MY: APP*";CHECK(startup_ui::fold(path)==startup_ui::fold(startup_delay::taskPath(other,me)));
  const auto task=startup_delay::definition(L"A & B",{L"C:\\A & B\\t.exe",L"<x>"},L"S-1-5-21-1",3);const std::u16string wide(task.begin(),task.end()),where(path.begin(),path.end());
  CHECK(task.find(L"A & B")==task.npos&&task.find(L"&lt;x&gt;")!=task.npos&&task.find(L"LeastPrivilege")!=task.npos&&startup_delay::minutes(where,wide)==3&&!startup_delay::minutes(u"\\Other\\x",wide)&&!startup_delay::minutes(where,u"<Delay>PT3H</Delay>"));
  {const auto swap=[&](const std::wstring& from,const std::wstring& to){auto out=task;out.replace(out.find(from),from.size(),to);return out;};using namespace startup_delay;
   CHECK(same(task,task)&&account(task)==L"S-1-5-21-1"&&opens(task).program==L"C:\\A & B\\t.exe"&&opens(task).arguments==L"<x>");
   CHECK(!same(swap(L"t.exe",L"u.exe"),task)&&!same(swap(L"&lt;x&gt;",L"y"),task)&&!same(swap(L"PT3M",L"PT5M"),task)&&!same(swap(L"LeastPrivilege",L"HighestAvailable"),task)&&!same(swap(L"Fixmere Startup",L"Someone"),task));
   const auto foreign=swap(L"Fixmere Startup",L"Someone");CHECK(!minutes(where,{foreign.begin(),foreign.end()}));
   CHECK(sameStart(L"\"C:\\A & B\\T.exe\"  <x>",opens(task))&&sameStart(L"C:\\A & B\\t.exe <x>",opens(task))&&!sameStart(L"\"C:\\A & B\\t.exe\" /new",opens(task))&&!sameStart(L"C:\\other.exe <x>",opens(task)));}
  CHECK(startup_delay::definition(L"x",{L"C:\\x.exe",L""},L"",1).find(L"<GroupId>S-1-5-32-545</GroupId>")!=std::wstring::npos);}
 {using startup_ui::programOf;CHECK(programOf(L"C:\\Apps\\App.Community\\app.exe /tray")==L"C:\\Apps\\App.Community\\app.exe"&&programOf(L"C:\\a.exe,1")==L"C:\\a.exe"&&programOf(L"C:\\a.exe/s")==L"C:\\a.exe"&&programOf(L"\"C:\\My.dlls\\b.exe\" -x")==L"C:\\My.dlls\\b.exe"&&programOf(L"C:\\x\\c.EXE")==L"C:\\x\\c.EXE"&&programOf(L"C:\\x\\noext -y")==L"C:\\x\\noext");}
 std::printf("%s startup insight (%d failures)\n",failures?"FAIL":"PASS",failures);return failures?1:0;
}
