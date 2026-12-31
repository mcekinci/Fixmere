#pragma once
#include "native_layout.hpp"
#include <array>
#include <cstdint>
#include <cwchar>

namespace home {
struct Tool {const wchar_t* name;const wchar_t* about;const wchar_t* x64;const wchar_t* x86;int icon;unsigned command;const wchar_t* args=nullptr;};
inline constexpr const wchar_t* tileName(const wchar_t* name){
 constexpr wchar_t prefix[]=L"Fixmere ";
 for(unsigned i=0;i<8;++i)if(name[i]!=prefix[i])return name;
 return name+8;
}
// Start here (Fixmere Files, Fixmere Disk, Windows Recovery); System maintenance (Fixmere Startup, Fixmere Cleaner, Fixmere Uninstaller, Fixmere Apps, Fixmere Privacy); Diagnostics (Fixmere Monitor, WDIAG, Drive Health,
// Fixmere Sensors); Troubleshoot and repair (Fixmere Repair, Fixmere Latency, Fixmere Crash Analyzer, Fixmere Network, Fixmere PE); Workspace (All tools, Fixmere Logs, Preferences).
inline constexpr std::array<int,20> cardOrder={0,10,6,1,2,3,19,15,17,4,11,14,5,16,13,12,18,7,8,9};
inline constexpr std::array<int,4> groupCounts={5,4,5,3};
// Tools that carry a "New" chip on their Home row for one release.
inline constexpr std::array<int,1> newTools={19};
inline constexpr unsigned Catalog=0xffff;
inline constexpr const wchar_t* arm64ToolPath(int index){
 switch(index){
 case 0:return L"..\\..\\Files\\ARM64\\FixmereFiles.exe";
 case 1:return L"FixmereStartup.exe";
 case 2:return L"..\\..\\Support\\ARM64\\FixmereCleaner.exe";
 case 5:return L"..\\..\\Support\\ARM64\\FixmereRepair.exe";
 case 7:return L"";
 case 8:case 9:return L"..\\..\\Workspace\\ARM64\\FixmereJob.exe";
 case 10:case 11:return L"..\\..\\Support\\ARM64\\FixmereDisk.exe";
 case 17:return L"Processes\\FixmereMonitor.exe"; // the same path as its All tools entry
 default:return nullptr;
 }
}
inline constexpr std::array<Tool,20> tools={{
 {L"Fixmere Files",L"Copy and compare files.",L"..\\..\\Files\\X64\\FixmereFiles.exe",L"..\\..\\Files\\X86\\FixmereFiles.exe",102,0},
 {L"Fixmere Startup",L"Review programs and services that start with Windows.",L"FixmereStartup.exe",L"FixmereStartup.exe",113,0},
 {L"Fixmere Cleaner",L"Review temporary files before cleaning.",L"..\\..\\Support\\X64\\FixmereCleaner.exe",L"..\\..\\Support\\X86\\FixmereCleaner.exe",115,0},
 {L"Fixmere Uninstaller",L"Uninstall programs and review leftover files and settings.",L"..\\..\\Support\\X64\\FixmereUninstaller.exe",L"..\\..\\Support\\X86\\FixmereUninstaller.exe",118,0},
 {L"WDIAG",L"Test CPU, memory, disks and heat.",L"FixmereHardwareDiagnostics.exe",L"FixmereHardwareDiagnostics.exe",110,0},
 {L"Fixmere Repair",L"Review and apply Windows repairs with undo.",L"..\\..\\Support\\X64\\FixmereRepair.exe",L"..\\..\\Support\\X86\\FixmereRepair.exe",122,0},
 {L"Windows Recovery",L"Repair unbootable Windows.",L"..\\..\\Support\\X64\\FixmereWindowsRecovery.exe",L"..\\..\\Support\\X86\\FixmereWindowsRecovery.exe",108,0},
 {L"All tools",L"Find every workspace tool and Windows shortcut.",L"",L"",116,Catalog},
 {L"Fixmere Logs",L"See what Windows recorded: crashes, disk and driver errors.",L"..\\..\\Workspace\\X64\\FixmereJob.exe",L"..\\..\\Workspace\\X86\\FixmereJob.exe",123,0,L"--page log"},
 {L"Preferences",L"Review workspace and tool settings.",L"..\\..\\Workspace\\X64\\FixmereJob.exe",L"..\\..\\Workspace\\X86\\FixmereJob.exe",112,0,L"--page preferences"},
 {L"Fixmere Disk",L"Image, restore and clone disks.",L"..\\..\\Support\\X64\\FixmereDisk.exe",L"..\\..\\Support\\X86\\FixmereDisk.exe",107,0},
 {L"Drive Health",L"Check SMART health, temperature and errors on every drive.",L"..\\..\\Support\\X64\\FixmereDisk.exe",L"..\\..\\Support\\X86\\FixmereDisk.exe",124,0,L"--drive-health"},
 {L"Fixmere Network",L"Fix network adapters with drivers from Windows or Fixmere.",L"..\\..\\Support\\X64\\FixmereNetwork.exe",L"..\\..\\Support\\X86\\FixmereNetwork.exe",106,0},
 {L"Fixmere Crash Analyzer",L"See why this PC blue-screened, which driver it points at and what to try.",L"..\\..\\Support\\X64\\FixmereCrashAnalyzer.exe",L"..\\..\\Support\\X86\\FixmereCrashAnalyzer.exe",111,0},
 {L"Fixmere Sensors",L"Watch temperatures, clocks, load, power and battery wear live.",L"..\\..\\Support\\X64\\FixmereSensors.exe",L"..\\..\\Support\\X86\\FixmereSensors.exe",132,0},
 {L"Fixmere Privacy",L"Turn off ads and suggestions in Windows.",L"..\\..\\Support\\X64\\FixmerePrivacy.exe",L"..\\..\\Support\\X86\\FixmerePrivacy.exe",135,0},
 {L"Fixmere Latency",L"Find the driver behind dropouts, lag and micro-freezes.",L"..\\..\\Support\\X64\\FixmereLatency.exe",L"..\\..\\Support\\X86\\FixmereLatency.exe",136,0},
 {L"Fixmere Monitor",L"See what slows this PC: processes, services, handles and network.",L"Processes\\FixmereMonitor.exe",L"Processes\\FixmereMonitor.exe",114,0},
 // The PE Builder is x64 only: no 32-bit path, so the tile says why on 32-bit Windows.
 {L"Fixmere PE",L"Make a Fixmere recovery USB stick or ISO from this PC's own Windows.",L"..\\..\\Support\\X64\\FixmerePEBuilder.exe",nullptr,121,0},
 {L"Fixmere Apps",L"Pick apps for this PC and copy the commands that install them.",L"..\\..\\Support\\X64\\FixmereApps.exe",L"..\\..\\Support\\X86\\FixmereApps.exe",137,0}
}};
// Leave the retired button IDs unused so a stale notification cannot run another tool.
inline constexpr int controlId(int index){return 100+index+(index>=13?2:0);}
inline int action(int id){
 if(id<100||id>controlId(int(tools.size())-1)||id==113||id==114)return -1;
 return id-100-(id>=115?2:0);
}
// Direct links on the Start here cards. Fixmere Disk takes "--mode <name>"; Windows Recovery opens its other pages by argument.
struct Link {int tool;const wchar_t* label;wchar_t glyph;const wchar_t* args;const wchar_t* x64=nullptr;const wchar_t* x86=nullptr;};
inline constexpr unsigned FirstLink=160;
// Fixmere Files's links open its Profile backup (customer data) and Home's own Map Network Drive.
inline constexpr std::array<Link,9> links={{
 {0,L"Profile backup",0xE77B,L"--profile-backup"},
 {0,L"Map network drive",0xE8CE,L"--network-drives",L"FixmereHome.exe",L"FixmereHome.exe"},
 {10,L"Capture",0xE722,L"--mode capture"},{10,L"Restore",0xE777,L"--mode restore"},{10,L"Clone",0xE8C8,L"--mode clone"},{10,L"Partitions",0xEDA2,L"--mode partitions"},{10,L"Verify image",0xE9D5,L"--mode verify"},
 {6,L"Account Recovery",0xE8D7,L"--account-recovery"},{6,L"Registry Viewer",0xE8F1,L"--registry-viewer"}
}};
inline int link(int id){return id>=int(FirstLink)&&id<int(FirstLink)+int(links.size())?id-int(FirstLink):-1;}
inline int linkWidth(const wchar_t* label,bool glyph){return glyph?40+8*int(wcslen(label)):26+7*int(wcslen(label));} // a generous estimate of the label at 9 pt (plus its glyph), so nothing is cut
struct Wheel {int remainder=0;int distance(int delta,unsigned lines,int page){if(!lines){remainder=0;return 0;}const int scale=lines==~0u?std::max(1,page):int(std::min(lines,100u))*18;const auto units=int64_t(remainder)+int64_t(delta)*scale;remainder=int(units%120);return int(units/120);}};
// strip: the This PC figures; recent: the bench log card (h 0 when hidden); cards: the three Start here cards (body.tiles holds
// the open button inside each); links: the direct links under a card's hairline; the other tools are 56 DIP rows.
struct Layout {layout::Box strip,notice,findings,recent;layout::Tiles body;std::array<layout::Box,groupCounts.size()+1> groups;std::array<layout::Box,3> cards;std::array<layout::Box,links.size()> links;bool linkGlyphs=false;};
inline constexpr int TileHeight=100,RowHeight=60,MaxRowHeight=88,LinkHeight=28;
inline Layout geometry(int width,bool notice=false,int recentRows=0,int viewHeight=0,int noticeHeight=44,int findingsHeight=0){
 Layout result;constexpr int gap=14,rowGap=8;
 result.strip={24,76,width-48,80};
 int y=result.strip.y+result.strip.h+14;
 result.notice={24,y,width-48,noticeHeight};if(notice)y+=noticeHeight+12;
 result.findings={24,y,width-48,findingsHeight};if(findingsHeight>0)y+=findingsHeight+14;
 result.recent={24,y,width-48,recentRows>0?44+recentRows*28:0};if(recentRows>0)y+=result.recent.h+14;
 result.groups[0]={28,y,width-56,24};result.body.labels.push_back(y);result.body.tiles.resize(tools.size());
 const bool stacked=width<760,wide=width>=1000;
 const int cell=(width-48-2*gap)/3,cardWidth=stacked?width-48:cell;
 // Link buttons flow left to right under the card's hairline and wrap inside it; side-by-side cards share the tallest card's height.
 // Glyphs show only when every card's links fit one line with them, so all cards look alike.
 bool& glyphs=result.linkGlyphs;glyphs=true;for(size_t card=0;card<3;++card){int x=-8;for(const auto& l:links)if(l.tool==cardOrder[card])x+=linkWidth(l.label,true)+8;if(x>cardWidth-32)glyphs=false;}
 // Links that need a second line split evenly, so none stands alone.
 std::array<int,3> lines{},split{};
 for(size_t card=0;card<3;++card){int all=-8,count=0;for(const auto& l:links)if(l.tool==cardOrder[card]){all+=linkWidth(l.label,glyphs)+8;++count;}split[card]=all>cardWidth-32?(count+1)/2:count;}
 const auto breaks=[&](size_t card,int at,int x,int w){return x&&(at==split[card]||x+w>cardWidth-32);};
 for(size_t card=0;card<3;++card){int x=0,n=0,at=0;for(const auto& l:links)if(l.tool==cardOrder[card]){const int w=linkWidth(l.label,glyphs);if(!n)n=1;else if(breaks(card,at,x,w)){++n;x=0;}x+=w+8;++at;}lines[card]=n;}
 const auto area=[&](size_t card){const int n=stacked?lines[card]:std::max({lines[0],lines[1],lines[2]});return n?12+n*(LinkHeight+4):0;};
 int top=y+32;
 for(size_t card=0;card<3;++card){
  const int index=cardOrder[card],x=stacked?24:24+int(card)*(cell+gap),h=TileHeight+area(card);
  result.cards[card]={x,top,cardWidth,h};
  const bool hasLinks=lines[card]>0;
  result.body.tiles[size_t(index)]={x+3,top+3,cardWidth-6,(hasLinks?TileHeight:h)-6};
  int lx=0,line=0,at=0;for(size_t i=0;i<links.size();++i)if(links[i].tool==index){const int w=linkWidth(links[i].label,glyphs);if(breaks(card,at++,lx,w)){++line;lx=0;}
   result.links[i]={x+16+lx,top+TileHeight+8+line*(LinkHeight+4),w,LinkHeight};lx+=w+8;}
  if(stacked)top+=h+gap;
 }
 const auto& last=result.cards[2];
 const int lowerTop=last.y+last.h+24;
 const int half=(width-48-gap)/2;
 // Wide: the first three groups sit side by side and Workspace is one row of three under them.
 const auto lower=[&](int rowHeight){
  result.body.labels.resize(1);size_t position=3;int bottom=0,groupTop=lowerTop,rowTop=lowerTop;
  for(size_t group=0;group<groupCounts.size();++group){
   if(wide&&group%3==0&&group)rowTop=bottom+20;
   const int left=24+int(group%3)*(cell+gap),label=wide?rowTop:groupTop;const bool across=wide&&group==3;
   result.body.labels.push_back(label);result.groups[group+1]={wide?left+4:28,label,wide?cell-8:width-56,24};
   for(int i=0;i<groupCounts[group];++i,++position){
    const layout::Box box=across?layout::Box{24+i*(cell+gap),label+32,cell,rowHeight}:wide?layout::Box{left,label+32+i*(rowHeight+rowGap),cell,rowHeight}:layout::Box{24+(i%2)*(half+gap),label+32+(i/2)*(rowHeight+rowGap),half,rowHeight};
    result.body.tiles[size_t(cardOrder[position])]=box;bottom=std::max(bottom,box.y+box.h);
   }
   groupTop=bottom+20;
  }
  return bottom;
 };
 int bottom=lower(RowHeight);
 // A window taller than the page grows the wide rows (up to MaxRowHeight) so the tiles spread evenly instead of leaving space below.
 if(wide&&viewHeight>bottom+24){const int rows=std::max({groupCounts[0],groupCounts[1],groupCounts[2]})+1;bottom=lower(std::min(MaxRowHeight,RowHeight+(viewHeight-bottom-24)/rows));}
 result.body.footer=bottom+20;result.body.height=bottom+24;
 return result;
}
}
