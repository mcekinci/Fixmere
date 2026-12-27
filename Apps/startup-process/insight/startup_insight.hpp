#pragma once
// What Fixmere Startup says about an item beyond its registry value: how much Windows measured it to use at sign-in,
// whether it can be turned off and why, and whether the PC starts faster since the last change.
// This header only works on text and numbers; startup_insight.cpp reads them from Windows.
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
namespace startup_insight {
constexpr std::uint64_t second=10000000ull,day=86400ull*second; // FILETIME units
constexpr std::size_t maxRecordChars=8u*1024*1024,maxProcesses=5000;
inline std::wstring lower(std::wstring text){for(auto& c:text)c=static_cast<wchar_t>(std::towlower(c));return text;}
inline std::wstring leaf(const std::wstring& path){const auto at=path.find_last_of(L"\\/");return lower(at==path.npos?path:path.substr(at+1));}

// ---- Windows' own sign-in record (System32\WDI\LogFiles\StartupInfo\*.xml) ----
struct Process {std::wstring path;std::uint64_t cpuMicros=0,diskBytes=0;std::uint32_t pid=0,parent=0;};
struct Record {std::uint64_t when=0;std::vector<Process> processes;};
struct Use {double cpuSeconds=0;std::uint64_t diskBytes=0,when=0;};
enum class Effect {None,Low,Medium,High};
namespace detail {
inline std::wstring decoded(std::wstring text){for(const auto& pair:{std::pair<const wchar_t*,wchar_t>{L"&lt;",L'<'},{L"&gt;",L'>'},{L"&quot;",L'"'},{L"&apos;",L'\''},{L"&amp;",L'&'}})for(std::size_t at=0;(at=text.find(pair.first,at))!=text.npos;++at)text.replace(at,wcslen(pair.first),1,pair.second);return text;}
inline std::wstring between(const std::wstring& text,const wchar_t* open,const wchar_t* close,std::size_t from=0){auto a=text.find(open,from);if(a==text.npos)return {};a+=wcslen(open);const auto b=text.find(close,a);return b==text.npos?std::wstring{}:text.substr(a,b-a);}
inline std::uint64_t number(const std::wstring& text){std::uint64_t value=0;for(const auto c:text){if(c<L'0'||c>L'9'||value>1000000000000000ull)return 0;value=value*10+static_cast<unsigned>(c-L'0');}return value;}
inline std::uint64_t element(const std::wstring& block,const std::wstring& name){auto at=block.find(L"<"+name);if(at==block.npos)return 0;at=block.find(L'>',at);return at==block.npos?0:number(between(block,L">",L"<",at));}
}
// Windows writes these files with a raw "&" in some paths, so an XML parser refuses them: this reads only the parts it needs.
inline Record parseRecord(const std::wstring& text,std::uint64_t when=0){
 Record out;out.when=when;if(text.size()>maxRecordChars)return out;
 for(std::size_t at=0;out.processes.size()<maxProcesses&&(at=text.find(L"<Process ",at))!=text.npos;){
  const auto next=text.find(L"<Process ",at+9),stop=text.find(L"</Process>",at);
  if(stop==text.npos)break;
  if(next!=text.npos&&next<stop){at=next;continue;} /* a cut-off block */
  const auto block=text.substr(at,stop-at);at=stop;
  Process p;p.path=lower(detail::decoded(detail::between(block,L" Name=\"",L"\"")));
  p.pid=static_cast<std::uint32_t>(detail::number(detail::between(block,L" PID=\"",L"\"")));
  p.parent=static_cast<std::uint32_t>(detail::element(block,L"ParentPID"));p.cpuMicros=detail::element(block,L"CpuUsage");p.diskBytes=detail::element(block,L"DiskUsage");
  if(!p.path.empty())out.processes.push_back(std::move(p));
 }
 return out;
}
// Programs that run other people's work: their numbers say nothing about one startup item.
inline bool sharedHost(const std::wstring& path){static const std::set<std::wstring> hosts={L"rundll32.exe",L"cmd.exe",L"powershell.exe",L"pwsh.exe",L"wscript.exe",L"cscript.exe",L"mshta.exe",L"svchost.exe",L"regsvr32.exe",L"explorer.exe",L"conhost.exe",L"msiexec.exe",L"dllhost.exe"};return hosts.count(leaf(path))!=0;}
// The program and everything it started, from the newest record that has it. Nothing when Windows did not measure it.
inline std::optional<Use> measured(const std::vector<Record>& newestFirst,const std::wstring& program){
 if(program.empty()||sharedHost(program))return {};
 const auto path=lower(program);
 for(const auto& record:newestFirst){
  std::set<std::uint32_t> family;std::vector<bool> in(record.processes.size());bool grew=false;Use use;use.when=record.when;
  const auto take=[&](std::size_t i){in[i]=true;grew=true;const auto& p=record.processes[i];if(p.pid)family.insert(p.pid);use.cpuSeconds+=static_cast<double>(p.cpuMicros)/1e6;use.diskBytes+=p.diskBytes;};
  for(std::size_t i=0;i<in.size();++i)if(record.processes[i].path==path)take(i);
  if(!grew)continue;
  while(grew){grew=false;for(std::size_t i=0;i<in.size();++i)if(!in[i]&&record.processes[i].parent&&family.count(record.processes[i].parent))take(i);}
  return use;
 }
 return {};
}
// The same limits Task Manager documents: over a second of processor time or 3 MB of disk is high.
inline Effect effect(const Use& use){return use.cpuSeconds>1||use.diskBytes>3u*1024*1024?Effect::High:use.cpuSeconds<.3&&use.diskBytes<300u*1024?Effect::Low:Effect::Medium;}
inline const wchar_t* effectText(Effect e){return e==Effect::High?L"High":e==Effect::Medium?L"Medium":e==Effect::Low?L"Low":L"Not measured";}
inline std::wstring decimal(double value){const auto tenths=static_cast<std::uint64_t>(value*10+.5);return std::to_wstring(tenths/10)+(tenths<100?L"."+std::to_wstring(tenths%10):L"");}
inline std::wstring amount(double value){return value<.05?L"<0.1":decimal(value);}
inline std::wstring useText(const Use& use){return amount(use.cpuSeconds)+L" s, "+amount(static_cast<double>(use.diskBytes)/1048576)+L" MB";}

// ---- Advice ----
enum class Kind {None,Safe,Choice,Keep,Unwanted,Look};
struct Advice {Kind kind=Kind::None;std::wstring reason;};
struct Facts {std::wstring name,program,publisher,unwanted;bool missing=false,unsignedFile=false;};
inline const wchar_t* adviceText(Kind k){static const wchar_t* const texts[]={L"",L"Safe to turn off",L"Your choice",L"Keep on",L"Often unwanted",L"Worth a look"};return texts[static_cast<std::size_t>(k)];}
inline bool flagged(Kind k){return k==Kind::Safe||k==Kind::Unwanted||k==Kind::Look;}
inline bool securityPublisher(const std::wstring& publisher){const auto p=lower(publisher);for(const auto* maker:{L"avast",L"avg tech",L"bitdefender",L"kaspersky",L"eset",L"malwarebytes",L"sophos",L"webroot",L"trend micro",L"norton",L"gen digital",L"mcafee",L"f-secure",L"withsecure",L"panda security",L"crowdstrike",L"sentinelone"})if(p.rfind(maker,0)==0)return true;return false;}
inline Advice advise(const Facts& f){
 const auto name=lower(f.name),file=leaf(f.program),path=lower(f.program),maker=lower(f.publisher);
 const auto starts=[&](const wchar_t* text){return name.rfind(text,0)==0||file.rfind(text,0)==0;};
 const auto in=[&](const wchar_t* folder){return path.find(folder)!=path.npos;};
 if(f.missing)return {Kind::Look,L"The program file is missing"};
 if(f.unsignedFile&&(in(L"\\temp\\")||in(L"\\downloads\\")||in(L"\\users\\public\\")))return {Kind::Look,in(L"\\temp\\")?L"Unsigned program in a Temp folder":in(L"\\downloads\\")?L"Unsigned program in a Downloads folder":L"Unsigned program in the Public folder"};
 // Keep needs the maker's signature: anyone can call a program SecurityHealth.
 struct Rule {const wchar_t* start;const wchar_t* maker;Kind kind;const wchar_t* reason;};
 static constexpr Rule keep[]={
  {L"securityhealth",L"microsoft",Kind::Keep,L"Shows Windows Security warnings"},{L"rtk",L"realtek",Kind::Keep,L"Sound helper"},{L"ravcpl",L"realtek",Kind::Keep,L"Sound helper"},{L"ravbg",L"realtek",Kind::Keep,L"Sound helper"},{L"waves",L"waves",Kind::Keep,L"Sound helper"},
  {L"syntp",L"synaptics",Kind::Keep,L"Touchpad helper"},{L"etdctrl",L"elan",Kind::Keep,L"Touchpad helper"},{L"igfx",L"intel",Kind::Keep,L"Graphics helper"}};
 for(const auto& rule:keep)if(starts(rule.start)&&maker.rfind(rule.maker,0)==0)return {rule.kind,rule.reason};
 if(!f.unwanted.empty()&&!securityPublisher(f.publisher))return {Kind::Unwanted,f.unwanted};
 static constexpr Rule known[]={
  {L"teams",L"",Kind::Safe,L"No messages until it is opened"},{L"ms-teams",L"",Kind::Safe,L"No messages until it is opened"},{L"discord",L"",Kind::Safe,L"No messages until it is opened"},{L"slack",L"",Kind::Safe,L"No messages until it is opened"},
  {L"telegram",L"",Kind::Safe,L"No messages until it is opened"},{L"whatsapp",L"",Kind::Safe,L"No messages until it is opened"},{L"zoom",L"",Kind::Safe,L"No calls until it is opened"},{L"webex",L"",Kind::Safe,L"No calls until it is opened"},{L"viber",L"",Kind::Safe,L"No messages until it is opened"},
  {L"steam",L"",Kind::Safe,L"Games update when it is opened"},{L"epicgames",L"",Kind::Safe,L"Games update when it is opened"},{L"eadesktop",L"",Kind::Safe,L"Games update when it is opened"},{L"ea desktop",L"",Kind::Safe,L"Games update when it is opened"},{L"battle.net",L"",Kind::Safe,L"Games update when it is opened"},{L"galaxyclient",L"",Kind::Safe,L"Games update when it is opened"},{L"goggalaxy",L"",Kind::Safe,L"Games update when it is opened"},{L"ubisoft",L"",Kind::Safe,L"Games update when it is opened"},
  {L"spotify",L"",Kind::Safe,L"Music plays once it is opened"},{L"ituneshelper",L"",Kind::Safe,L"iTunes still opens by hand"},
  {L"adobeaamupdater",L"",Kind::Safe,L"Adobe apps still open by hand"},{L"updaterstartuputility",L"",Kind::Safe,L"Adobe apps still open by hand"},{L"adobegcinvoker",L"",Kind::Safe,L"Adobe apps still open by hand"},{L"ccxprocess",L"",Kind::Safe,L"Adobe apps still open by hand"},{L"adobe creative cloud",L"",Kind::Safe,L"Adobe apps still open by hand"},
  {L"googlechromeautolaunch",L"",Kind::Safe,L"The browser still opens by hand"},{L"microsoftedgeautolaunch",L"",Kind::Safe,L"The browser still opens by hand"},{L"opera browser assistant",L"",Kind::Safe,L"The browser still opens by hand"},
  {L"abdownloadmanager",L"",Kind::Safe,L"Still opens by hand"},{L"ab download manager",L"",Kind::Safe,L"Still opens by hand"},{L"misterdownloadmanager",L"",Kind::Safe,L"Still opens by hand"},{L"idman",L"",Kind::Safe,L"Still opens by hand"},{L"fdm",L"",Kind::Safe,L"Still opens by hand"},{L"free download manager",L"",Kind::Safe,L"Still opens by hand"},{L"utorrent",L"",Kind::Safe,L"Still opens by hand"},{L"bittorrent",L"",Kind::Safe,L"Still opens by hand"},{L"qbittorrent",L"",Kind::Safe,L"Still opens by hand"},{L"ccleaner",L"",Kind::Safe,L"Still opens by hand"},
  {L"onedrive",L"",Kind::Choice,L"Files stop syncing until it is opened"},{L"dropbox",L"",Kind::Choice,L"Files stop syncing until it is opened"},{L"googledrive",L"",Kind::Choice,L"Files stop syncing until it is opened"},{L"icloud",L"",Kind::Choice,L"Files stop syncing until it is opened"},{L"megasync",L"",Kind::Choice,L"Files stop syncing until it is opened"},{L"nextcloud",L"",Kind::Choice,L"Files stop syncing until it is opened"},
  {L"nordvpn",L"",Kind::Choice,L"The VPN stays off until it is opened"},{L"expressvpn",L"",Kind::Choice,L"The VPN stays off until it is opened"},{L"protonvpn",L"",Kind::Choice,L"The VPN stays off until it is opened"},{L"1password",L"",Kind::Choice,L"Passwords fill in once it is opened"},{L"bitwarden",L"",Kind::Choice,L"Passwords fill in once it is opened"},
  {L"lghub",L"",Kind::Choice,L"Custom keys and lights wait until it is opened"},{L"razer",L"",Kind::Choice,L"Custom keys and lights wait until it is opened"},{L"icue",L"",Kind::Choice,L"Custom keys and lights wait until it is opened"},{L"corsair",L"",Kind::Choice,L"Custom keys and lights wait until it is opened"},{L"steelseries",L"",Kind::Choice,L"Custom keys and lights wait until it is opened"},
  {L"sunjavaupdatesched",L"",Kind::Choice,L"Java stops checking for updates by itself"},{L"jusched",L"",Kind::Choice,L"Java stops checking for updates by itself"},{L"epson",L"",Kind::Choice,L"Printer messages may stop"}};
 for(const auto& rule:known)if(starts(rule.start))return {rule.kind,rule.reason};
 if(securityPublisher(f.publisher)&&name.find(L"browser")==name.npos)return {Kind::Keep,L"Part of the security software"};
 for(const auto* host:{L"powershell.exe",L"pwsh.exe",L"wscript.exe",L"cscript.exe",L"mshta.exe",L"cmd.exe"})if(file==host)return {Kind::Look,L"Starts a script or command, not a program"};
 if(f.unsignedFile&&in(L"\\appdata\\"))return {Kind::Look,L"Unsigned program in a user folder"};
 return {};
}

// ---- Start times (Diagnostics-Performance log) ----
struct Boot {std::uint64_t when=0;std::uint32_t milliseconds=0;};
struct Slow {std::wstring name;unsigned times=0;};
struct Timing {bool read=false;std::uint32_t error=0;std::vector<Boot> boots;std::vector<Slow> slow;}; // boots: newest first
inline std::wstring eventData(const std::wstring& xml,const std::wstring& name){for(const auto quote:{L"'",L"\""}){const auto at=xml.find(L"<Data Name="+std::wstring(quote)+name+quote);if(at!=xml.npos){const auto open=xml.find(L'>',at);if(open!=xml.npos&&xml[open-1]!=L'/')return detail::decoded(detail::between(xml,L">",L"<",open));}}return {};}
struct Help {enum class State {NoChange,Need,Faster,Slower,Same} state=State::NoChange;unsigned before=0,after=0;std::uint32_t beforeMs=0,afterMs=0;std::uint64_t first=0,last=0;};
// One start can be slow by chance, so three before are compared with three after. Changes less than a day apart count as one.
constexpr unsigned wanted=3;
inline Help helped(const std::vector<Boot>& boots,std::vector<std::uint64_t> changes){
 Help out;if(changes.empty())return out;
 std::sort(changes.rbegin(),changes.rend());out.last=out.first=changes.front();for(const auto when:changes)if(out.first-when<=day)out.first=when;
 std::uint64_t before=0,after=0;
 for(const auto& boot:boots){if(boot.when>out.last&&out.after<wanted){after+=boot.milliseconds;++out.after;}else if(boot.when<out.first&&out.before<wanted){before+=boot.milliseconds;++out.before;}}
 if(out.before)out.beforeMs=static_cast<std::uint32_t>(before/out.before);if(out.after)out.afterMs=static_cast<std::uint32_t>(after/out.after);
 if(out.before<wanted||out.after<wanted){out.state=Help::State::Need;return out;}
 const auto gap=out.beforeMs>out.afterMs?out.beforeMs-out.afterMs:out.afterMs-out.beforeMs;
 out.state=gap<3000||gap<out.beforeMs/10?Help::State::Same:out.beforeMs>out.afterMs?Help::State::Faster:Help::State::Slower;return out;
}
inline std::uint32_t seconds(std::uint32_t milliseconds){return (milliseconds+500)/1000;}
inline std::wstring helpTitle(const Help& h){switch(h.state){
 case Help::State::NoChange:return L"Start times so far";
 case Help::State::Need:return h.before<wanted?L"Too few measured starts from before the change to compare":L"Not enough starts yet to tell";
 case Help::State::Faster:return L"Starts are about "+std::to_wstring(seconds(h.beforeMs-h.afterMs))+L" seconds faster";
 case Help::State::Slower:return L"Starts are about "+std::to_wstring(seconds(h.afterMs-h.beforeMs))+L" seconds slower";
 default:return L"No clear difference so far";}}

// What one item carries in the list.
struct Insight {std::wstring program;bool missing=false,unsignedFile=false;std::optional<Use> use;Advice advice;unsigned delay=0;bool returned=false,changed=false;std::shared_ptr<void> logo;}; // logo: an HICON; delay: minutes; returned: the item's own entry is back beside its delay; changed: with another start command
}
