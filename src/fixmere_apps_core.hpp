#pragma once
// Fixmere Apps without Windows calls: the command text, saved sets and recognising installed programs.
#include <algorithm>
#include <bitset>
#include <cwctype>
#include <string>
#include <string_view>
#include <vector>
#include "fixmere_apps_list.hpp"
namespace fixmere_apps {
using Selection=std::bitset<apps.size()>;
struct Quick {const wchar_t* name;std::vector<const wchar_t*> ids;};
inline const std::vector<Quick>& quickPicks(){
 static const std::vector<Quick> all={
  {L"Fresh PC",{L"Google.Chrome",L"7zip.7zip",L"VideoLAN.VLC",L"Adobe.Acrobat.Reader.64-bit",L"Notepad++.Notepad++",L"voidtools.Everything",L"Microsoft.PowerToys"}},
  {L"Office",{L"Google.Chrome",L"7zip.7zip",L"Adobe.Acrobat.Reader.64-bit",L"TheDocumentFoundation.LibreOffice",L"Mozilla.Thunderbird",L"Zoom.Zoom",L"Microsoft.Teams"}},
  {L"Technician",{L"7zip.7zip",L"voidtools.Everything",L"WinDirStat.WinDirStat",L"Rufus.Rufus",L"CrystalDewWorld.CrystalDiskInfo",L"CPUID.CPU-Z",L"REALiX.HWiNFO",L"PuTTY.PuTTY",L"Famatech.AdvancedIPScanner"}},
  {L"Developer",{L"Microsoft.VisualStudioCode",L"Git.Git",L"OpenJS.NodeJS.LTS",L"Python.Python.3.14",L"Microsoft.PowerShell",L"Microsoft.WindowsTerminal",L"GitHub.cli",L"Docker.DockerDesktop"}},
  {L"Gaming",{L"Valve.Steam",L"EpicGames.EpicGamesLauncher",L"GOG.Galaxy",L"Discord.Discord",L"Blizzard.BattleNet",L"ElectronicArts.EADesktop",L"Ubisoft.Connect",L"Playnite.Playnite"}}};
 return all;}
inline std::wstring lower(std::wstring_view text){std::wstring out(text);for(auto& c:out)c=wchar_t(std::towlower(c));return out;}
inline std::wstring trimmed(std::wstring_view text){const auto from=text.find_first_not_of(L" \t\r\n\xFEFF");return from==std::wstring_view::npos?L"":std::wstring(text.substr(from,text.find_last_not_of(L" \t\r\n")-from+1));}
inline int indexOf(std::wstring_view id){const auto want=lower(id);for(size_t i=0;i<apps.size();++i)if(!apps[i].page&&lower(apps[i].id)==want)return int(i);return -1;}
// The same command OpenWin writes. Every ID comes from the built-in list, never from a file.
inline std::wstring command(const App& app){return std::wstring(L"winget install --id \"")+app.id+L"\" --source "+(app.store?L"msstore":L"winget")+L" --exact --silent --accept-package-agreements --accept-source-agreements --disable-interactivity";}
// No line break after the last command: it waits for Enter.
inline std::wstring commands(const Selection& chosen){std::wstring out;for(size_t i=0;i<apps.size();++i)if(chosen[i]&&!apps[i].page){if(!out.empty())out+=L"\r\n";out+=command(apps[i]);}return out;}
inline bool matches(const App& app,std::wstring_view search){const auto want=lower(trimmed(search));if(want.empty())return true;
 return lower(std::wstring(app.name)+L"\n"+app.about+L"\n"+app.id+L"\n"+app.listed).find(want)!=std::wstring::npos;}
inline std::wstring writeSet(const Selection& chosen){std::wstring out=L"# Fixmere Apps set: one WinGet package ID per line\r\n";for(size_t i=0;i<apps.size();++i)if(chosen[i]&&!apps[i].page)out+=std::wstring(apps[i].id)+L"\r\n";return out;}
struct Set {Selection chosen;int skipped=0;}; // skipped: lines that are not in Fixmere's list
inline Set readSet(std::wstring_view text){Set set;
 while(!text.empty()){const auto end=text.find(L'\n');const auto line=trimmed(text.substr(0,end));text=end==std::wstring_view::npos?std::wstring_view{}:text.substr(end+1);
  if(line.empty()||line[0]==L'#')continue;const int i=line.size()<=128?indexOf(line):-1;if(i<0)++set.skipped;else set.chosen.set(size_t(i));}
 return set;}
// "7-Zip 24.09 (x64)" and "Mozilla Firefox (x64 en-US)" become "7-zip" and "mozilla firefox": no brackets, no version at the end. "HWiNFO\u00AE 64" is "hwinfo".
inline std::wstring plainName(std::wstring_view name){auto text=lower(name);std::wstring out;int depth=0;for(wchar_t c:text){if(c==L'('||c==L'[')++depth;else if(c==L')'||c==L']')depth=std::max(0,depth-1);else if(!depth&&c!=0xAE&&c!=0x2122)out+=c;}
 for(;;){out=trimmed(out);const auto space=out.rfind(L' ');if(space==std::wstring::npos)return out;const auto last=out.substr(space+1);
  const bool version=last.find(L'.')!=std::wstring::npos&&last.find_first_not_of(L"v0123456789.-_")==std::wstring::npos;
  if(!version&&last!=L"-"&&last!=L"version"&&last!=L"x64"&&last!=L"x86"&&last!=L"64-bit"&&last!=L"32-bit"&&last!=L"64"&&last!=L"release"&&last!=L"en-us")return out;
  out.resize(space);}}
// "Python 3.14.11" is Python 3.14, but "Python 3.10.11" is not.
inline bool sameVersion(std::wstring_view program,std::wstring_view app){return program.size()>app.size()&&program.substr(0,app.size())==app&&program[app.size()]==L'.'&&std::iswdigit(app.back())&&program.find(L' ',app.size())==std::wstring_view::npos;}
// A hint only: the name must be the same, so an unusual name in Windows is missed rather than guessed. Store apps are listed by package name.
inline Selection installed(const std::vector<std::wstring>& programs){std::vector<std::wstring> names;for(auto& p:programs)names.push_back(plainName(p));std::sort(names.begin(),names.end());
 const auto has=[&](const std::wstring& n){return !n.empty()&&std::binary_search(names.begin(),names.end(),n);};Selection out;
 std::vector<std::wstring> full;for(auto& p:programs)full.push_back(trimmed(lower(p).substr(0,p.find(L'('))));
 const auto found=[&](const wchar_t* name){const auto plain=plainName(name),exact=trimmed(lower(name));if(plain==trimmed(exact.substr(0,exact.find(L'('))))return has(plain);
  const auto base=trimmed(exact.substr(0,exact.find(L'(')));return std::any_of(full.begin(),full.end(),[&](const std::wstring& p){return p==base||sameVersion(p,base);});}; // the app's own name ends in a version
 for(size_t i=0;i<apps.size();++i)out[i]=found(apps[i].name)||(*apps[i].listed&&found(apps[i].listed))||has(lower(apps[i].id));return out;}
}
