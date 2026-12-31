#pragma once
// A delayed start for a Run entry: the entry is turned off (with its usual undo record) and this sign-in task starts the same command a few minutes later.
#include "startup_tasks.hpp"
#include "../insight/startup_insight.hpp"
#include <cwctype>
#include <optional>
namespace startup_delay {
inline constexpr wchar_t folder[]=L"\\Fixmere\\Delayed start\\";
struct Command {std::wstring program,arguments;};
// The program and arguments exactly as stored. Nothing when it is unclear which program would start.
inline std::optional<Command> split(const std::wstring& command,const std::function<bool(const std::wstring&)>& exists){
 Command out;const auto trimmed=[](std::wstring s){const auto a=s.find_first_not_of(L" \t"),b=s.find_last_not_of(L" \t");return a==s.npos?std::wstring{}:s.substr(a,b-a+1);};const auto text=trimmed(command);
 if(text.empty()||text.find_first_of(L"\r\n")!=text.npos||text.find(L'\0')!=text.npos)return {};
 if(text[0]==L'"'){const auto end=text.find(L'"',1);if(end==text.npos||(end+1<text.size()&&text[end+1]!=L' '&&text[end+1]!=L'\t'))return {};out={text.substr(1,end-1),trimmed(text.substr(end+1))};return exists(out.program)?std::optional<Command>(out):std::nullopt;}
 // Without quotes Windows tries the shortest path first, so this does too.
 for(std::size_t end=text.find_first_of(L" \t");;end=text.find_first_of(L" \t",end+1)){out={text.substr(0,end),end==text.npos?std::wstring{}:trimmed(text.substr(end))};if(exists(out.program))return out;if(end==text.npos)return {};}
}
// One fixed task name per entry, so the task is found again without a second record. userSid: whose entry it is; two accounts can have the same entry.
inline std::wstring taskPath(const startup_core::RegistryId& id,const std::wstring& userSid){
 std::uint64_t hash=14695981039346656037ull;const auto mix=[&](std::uint64_t v){hash=(hash^v)*1099511628211ull;};mix(static_cast<unsigned>(id.hive));mix(static_cast<unsigned>(id.view));for(const auto* part:{&id.key,&id.name}){for(const auto c:*part)mix(std::towlower(static_cast<wchar_t>(c)));mix(0x10000);}for(const auto c:userSid)mix(c);
 std::wstring name;for(const auto c:id.name)if(name.size()<60)name+=c<32||wcschr(L"\\/:*?\"<>|.",static_cast<wchar_t>(c))||(c>=0xd800&&c<=0xdfff)?L'_':static_cast<wchar_t>(c);
 wchar_t tail[20]{};swprintf_s(tail,L"-%016llx",static_cast<unsigned long long>(hash));return folder+name+tail;
}
inline std::wstring escaped(const std::wstring& text){std::wstring out;for(const auto c:text)switch(c){case L'&':out+=L"&amp;";break;case L'<':out+=L"&lt;";break;case L'>':out+=L"&gt;";break;case L'"':out+=L"&quot;";break;default:out+=c;}return out;}
// userSid: whose entry it is; empty: every user's (a machine entry).
inline std::wstring definition(const std::wstring& name,const Command& command,const std::wstring& userSid,unsigned minutes){
 return L"<?xml version=\"1.0\" encoding=\"UTF-16\"?><Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\"><RegistrationInfo><Author>Fixmere Startup</Author><Description>Starts "+escaped(name)+L" "+std::to_wstring(minutes)+(minutes==1?L" minute":L" minutes")+L" after sign-in. Set in Fixmere Startup, which can put the normal start back.</Description></RegistrationInfo>"
  L"<Triggers><LogonTrigger><Enabled>true</Enabled>"+(userSid.empty()?std::wstring{}:L"<UserId>"+userSid+L"</UserId>")+L"<Delay>PT"+std::to_wstring(minutes)+L"M</Delay></LogonTrigger></Triggers>"
  L"<Principals><Principal id=\"Author\">"+(userSid.empty()?std::wstring(L"<GroupId>S-1-5-32-545</GroupId>"):L"<UserId>"+userSid+L"</UserId><LogonType>InteractiveToken</LogonType>")+L"<RunLevel>LeastPrivilege</RunLevel></Principal></Principals>"
  L"<Settings><MultipleInstancesPolicy>Parallel</MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries><StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><AllowHardTerminate>false</AllowHardTerminate><ExecutionTimeLimit>PT0S</ExecutionTimeLimit><Priority>5</Priority></Settings>"
  L"<Actions Context=\"Author\"><Exec><Command>"+escaped(L"\""+command.program+L"\"")+L"</Command>"+(command.arguments.empty()?std::wstring{}:L"<Arguments>"+escaped(command.arguments)+L"</Arguments>")+L"</Exec></Actions></Task>";
}
// Whether Fixmere made this task, and what it starts.
inline bool made(const std::wstring& xml){return xml.find(L"<Author>Fixmere Startup</Author>")!=xml.npos;}
inline Command opens(const std::wstring& xml){using namespace startup_insight::detail;Command out{decoded(between(xml,L"<Command>",L"</Command>")),decoded(between(xml,L"<Arguments>",L"</Arguments>"))};auto& p=out.program;if(p.size()>1&&p.front()==L'"'&&p.back()==L'"')p=p.substr(1,p.size()-2);return out;}
inline std::wstring account(const std::wstring& xml){using namespace startup_insight::detail;const auto who=between(xml,L"<Principals>",L"</Principals>");const auto user=between(who,L"<UserId>",L"</UserId>");return user.empty()?between(who,L"<GroupId>",L"</GroupId>"):user;}
// Whether a stored task does what was asked for. The account is compared apart: Windows may store it as a name.
inline bool same(const std::wstring& stored,const std::wstring& wanted){const auto a=opens(stored),b=opens(wanted);const auto delay=[](const std::wstring& xml){return startup_insight::detail::between(xml,L"<Delay>",L"</Delay>");};return made(stored)&&!b.program.empty()&&a.program==b.program&&a.arguments==b.arguments&&delay(stored)==delay(wanted)&&stored.find(L"HighestAvailable")==stored.npos;}
// Whether a start command, as stored in the registry, opens the same thing as the task.
inline bool sameStart(const std::wstring& command,const Command& task){const auto parts=split(command,[&](const std::wstring& path){return !_wcsicmp(path.c_str(),task.program.c_str());});return parts&&parts->arguments==task.arguments;}
// The delay a task has, in minutes; 0 when it is not one of these tasks.
inline unsigned minutes(const std::u16string& path,const std::u16string& xml){
 const std::wstring where(path.begin(),path.end());if(_wcsnicmp(where.c_str(),folder,wcslen(folder))||!made({xml.begin(),xml.end()}))return 0;
 const auto at=xml.find(u"<Delay>PT");if(at==xml.npos)return 0;unsigned value=0;std::size_t n=at+9;for(;n<xml.size()&&xml[n]>=u'0'&&xml[n]<=u'9'&&value<1000;++n)value=value*10+static_cast<unsigned>(xml[n]-u'0');return n<xml.size()&&xml[n]==u'M'?value:0;
}
// Both return a Windows status and check the result afterwards. A task that Fixmere did not make is never replaced or removed.
HRESULT set(const std::wstring& path,const std::wstring& definition,bool everyone);
HRESULT remove(const std::wstring& path);
}
