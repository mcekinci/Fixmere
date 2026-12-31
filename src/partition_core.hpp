#pragma once
// Fixmere Disk > Partitions: what may be done to a disk, and what the disk looks like afterwards.
// Pure rules: nothing here reads or writes a disk. The engine asks refuse() again with a fresh reading before every step.
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace partition {
inline constexpr std::uint64_t MiB=1ull<<20,GiB=1ull<<30;
enum class Style {Raw,Gpt,Mbr};
enum class Kind {Efi,Msr,Data,Recovery,Other,Free};
struct Block {
 Kind kind=Kind::Free;std::uint64_t start=0,length=0,used=0;std::wstring label,fs;wchar_t letter=0;
 bool windows=false,  /* the running Windows */
      holdsWindows=false, /* a Windows that is not running */
      startsPc=false, /* its boot files */
      pageFile=false,locked=false /* BitLocker, not unlocked */;
 std::uint64_t reclaimable=UINT64_MAX; /* what Windows says shrinking can free; unknown until asked */
 std::uint64_t fsLength=0;             /* size of the file system, 0 when unknown */
 std::uint64_t end()const{return start+length;}
};
struct Model {std::uint64_t bytes=0;std::uint32_t logical=512;Style style=Style::Raw;bool running=false,readOnly=false,offline=false,extended=false;
 std::wstring blocked; /* why the whole disk is off limits: dynamic disk, Storage Spaces, unreadable */std::vector<Block> parts;};
enum class Do {Create,Format,Label,Letter,Shrink,Extend,Delete,Clean,Initialise};
struct Step {Do what=Do::Create;std::uint64_t start=0,bytes=0;std::wstring fs,label;wchar_t letter=0;Style style=Style::Gpt;};

// Windows itself keeps an empty MBR or GPT on removable disks, also right after a clean: still a disk that can be set up either way.
inline bool emptyDisk(const Model& m){return m.parts.empty()&&!m.extended;}
inline std::uint64_t up(std::uint64_t v){return (v+MiB-1)/MiB*MiB;}
inline std::uint64_t down(std::uint64_t v){return v/MiB*MiB;}
// Where partitions may stand. The last MiB stays free: GPT keeps its second table there. MBR cannot address more than 2^32 sectors.
inline std::uint64_t usableEnd(const Model& m){
 std::uint64_t end=m.bytes>2*MiB?down(m.bytes)-MiB:0;
 return m.style==Style::Mbr?(std::min)(end,down((1ull<<32)*m.logical)):end;
}
// All partitions in disk order with the free space between them. Gaps under 1 MiB are alignment, not free space.
inline std::vector<Block> blocks(const Model& m){
 auto parts=m.parts;std::sort(parts.begin(),parts.end(),[](const Block& a,const Block& b){return a.start<b.start;});
 std::vector<Block> out;std::uint64_t at=MiB;const auto end=usableEnd(m);
 const auto gap=[&](std::uint64_t to){to=(std::min)(down(to),end);const auto from=up(at);if(to>from){Block f;f.start=from;f.length=to-from;out.push_back(f);}};
 if(m.style==Style::Raw)return out;
 for(const auto& p:parts){gap(p.start);out.push_back(p);at=(std::max)(at,p.end());}
 gap(end);return out;
}
inline const Block* partAt(const Model& m,std::uint64_t start){for(const auto& p:m.parts)if(p.start==start)return &p;return nullptr;}
inline std::uint64_t freeAfter(const Model& m,const Block& p){for(const auto& b:blocks(m))if(b.kind==Kind::Free&&b.start==up(p.end()))return b.end()-p.end();return 0;}
inline const Block* nextPart(const Model& m,const Block& p){const Block* next=nullptr;for(const auto& b:m.parts)if(b.start>=p.end()&&(!next||b.start<next->start))next=&b;return next;}
inline std::wstring name(const Block& p){
 const std::wstring kind=p.kind==Kind::Efi?L"EFI":p.kind==Kind::Msr?L"Reserved":p.kind==Kind::Recovery?L"Recovery":p.windows||p.holdsWindows?L"Windows":p.kind==Kind::Other?L"Unknown partition":L"Data";
 const auto& text=p.label.empty()?kind:p.label;return p.letter?text+L" ("+p.letter+L":)":text;
}
// File system limits, or empty. FAT32 above 32 GB is Windows' own formatting limit.
inline std::wstring badFormat(const std::wstring& fs,std::uint64_t bytes,std::uint32_t logical){
 if(fs==L"NTFS"||fs==L"exFAT")return bytes<16*MiB?fs+L" needs at least 16 MB.":L"";
 if(fs!=L"FAT32")return L"Choose NTFS, exFAT or FAT32.";
 if(bytes>32*GiB)return L"Windows formats FAT32 up to 32 GB. Choose exFAT, or make the partition smaller.";
 return bytes<(logical>=4096?260:64)*MiB?L"The partition is too small for FAT32.":L"";
}
inline std::wstring badLabel(const std::wstring& fs,const std::wstring& label){
 if(label.size()>(fs==L"NTFS"?32u:11u))return fs==L"NTFS"?L"A name can have 32 characters.":L"A name can have 11 characters on "+fs+L".";
 return label.find_first_of(L"*?/\\|,;:+=<>[]\"")!=std::wstring::npos?L"A name cannot contain * ? / \\ | , ; : + = < > [ ] or quotes.":L"";
}
// Why this step cannot run on this disk, in words for the technician. Empty: it can.
inline std::wstring refuse(const Model& m,const Step& s){
 if(!m.blocked.empty())return m.blocked;
 if(m.offline)return L"This disk is offline. Bring it online first.";
 if(m.readOnly)return L"This disk is write protected.";
 if(s.what==Do::Clean)return m.running?L"This disk runs Windows now.":L"";
 if(s.what==Do::Initialise){
  if(m.running)return L"This disk runs Windows now.";
  if(!emptyDisk(m))return L"Only an empty disk can be set up. Clean it first.";
  return s.style==Style::Raw?L"Choose GPT or MBR.":L"";
 }
 if(m.style==Style::Raw)return L"This disk is not set up yet. Choose GPT or MBR first.";
 if(m.extended&&s.what!=Do::Format&&s.what!=Do::Label&&s.what!=Do::Letter)return L"This disk has an extended partition. Fixmere does not change those.";
 if(s.what==Do::Create){
  if(m.style==Style::Mbr&&m.parts.size()>=4)return L"An MBR disk can have four partitions, and it has four.";
  if(m.style==Style::Gpt&&m.parts.size()>=128)return L"This disk already has 128 partitions.";
  if(!s.bytes||s.start%MiB||s.bytes%MiB)return L"Sizes and positions must be whole megabytes.";
  bool fits=false;for(const auto& b:blocks(m))fits=fits||(b.kind==Kind::Free&&s.start>=b.start&&s.bytes<=b.length&&s.start-b.start<=b.length-s.bytes);
  if(!fits)return L"There is not enough free space there.";
  const auto why=badFormat(s.fs,s.bytes,m.logical);if(!why.empty())return why;
  if(s.letter)for(const auto& p:m.parts)if(p.letter==s.letter)return L"That drive letter is in use.";
  return badLabel(s.fs,s.label);
 }
 const auto* p=partAt(m,s.start);if(!p)return L"That partition is no longer there.";
 const bool system=p->windows||p->startsPc;
 if(s.what==Do::Delete||s.what==Do::Format){
  if(p->windows)return L"Windows is running from it.";
  if(p->startsPc)return L"This PC needs it to start.";
  if(p->pageFile)return L"Windows keeps its page file on it.";
  if(m.running&&p->kind!=Kind::Data)return L"The running Windows may need it.";
  if(s.what==Do::Delete)return L"";
  if(p->kind!=Kind::Data)return L"Only data partitions can be formatted here.";
  const auto why=badFormat(s.fs,p->length,m.logical);return why.empty()?badLabel(s.fs,s.label):why;
 }
 if(p->kind!=Kind::Data)return L"Only data and Windows partitions can be changed this way.";
 if(p->locked)return L"BitLocker has locked it. Unlock it first.";
 if(s.what==Do::Letter){
  if(system)return L"The running Windows needs its letter.";
  if(s.letter&&(s.letter<L'C'||s.letter>L'Z'))return L"Choose a letter from C to Z.";
  for(const auto& other:m.parts)if(s.letter&&other.start!=p->start&&other.letter==s.letter)return L"That drive letter is in use.";
  return L"";
 }
 if(p->fs.empty())return L"It has no file system that Windows can read. Format it first.";
 if(s.what==Do::Label)return badLabel(p->fs,s.label);
 if(p->fs!=L"NTFS")return L"Only NTFS can change size. This is "+p->fs+L".";
 if(!s.bytes||s.bytes%MiB)return L"Sizes must be whole megabytes.";
 if(s.what==Do::Shrink){
  if(s.bytes>=p->length||p->length-s.bytes<p->used+16*MiB)return L"Its files need more room than that.";
  return s.bytes>p->reclaimable?L"Windows can free only "+std::to_wstring(p->reclaimable/MiB)+L" MB here: files that cannot move are in the way.":L"";
 }
 const auto room=freeAfter(m,*p);if(s.bytes<=room)return L"";
 if(room)return L"There is only "+std::to_wstring(room/MiB)+L" MB free after it.";
 const auto* next=nextPart(m,*p);
 return next?name(*next)+L" is in the way: free space must come directly after the partition.":L"There is no free space after it.";
}
// The disk after a step that refuse() allows.
inline Model after(Model m,const Step& s){
 Block* p=nullptr;for(auto& b:m.parts)if(b.start==s.start)p=&b;
 switch(s.what){
 case Do::Clean:m.parts.clear();m.style=Style::Raw;m.extended=false;break;
 case Do::Initialise:m.style=s.style;if(s.style==Style::Gpt){Block r;r.kind=Kind::Msr;r.start=34ull*m.logical;r.length=16*MiB-r.start;m.parts.push_back(r);}break; /* Windows adds this 16 MB itself */
 case Do::Create:{Block b;b.kind=Kind::Data;b.start=s.start;b.length=b.fsLength=s.bytes;b.fs=s.fs;b.label=s.label;b.letter=s.letter;m.parts.push_back(b);break;}
 case Do::Delete:m.parts.erase(std::remove_if(m.parts.begin(),m.parts.end(),[&](const Block& b){return b.start==s.start;}),m.parts.end());break;
 case Do::Format:if(p){p->fs=s.fs;p->label=s.label;p->used=0;p->locked=false;p->fsLength=p->length;p->reclaimable=UINT64_MAX;}break;
 case Do::Label:if(p)p->label=s.label;break;
 case Do::Letter:if(p)p->letter=s.letter;break;
 case Do::Shrink:if(p){p->length-=s.bytes;p->fsLength=p->length;if(p->reclaimable!=UINT64_MAX)p->reclaimable-=s.bytes;}break;
 case Do::Extend:if(p){p->length+=s.bytes;p->fsLength=p->length;if(p->reclaimable!=UINT64_MAX)p->reclaimable+=s.bytes;}break;
 }
 return m;
}
// Replays the list. The first step that no longer fits stops it: bad is its index and why says what is wrong.
struct Plan {Model result;std::size_t bad=SIZE_MAX;std::wstring why;bool ok()const{return bad==SIZE_MAX;}};
inline Plan replay(const Model& now,const std::vector<Step>& steps){
 Plan plan{now};for(std::size_t i=0;i<steps.size();++i){plan.why=refuse(plan.result,steps[i]);if(!plan.why.empty()){plan.bad=i;return plan;}plan.result=after(std::move(plan.result),steps[i]);}
 return plan;
}
// What the plan destroys on the disk as it is now: the review names each of these.
inline std::vector<const Block*> lost(const Model& now,const std::vector<Step>& steps){
 std::vector<const Block*> out;for(const auto& p:now.parts)for(const auto& s:steps)if(s.what==Do::Clean||((s.what==Do::Delete||s.what==Do::Format)&&s.start==p.start)){out.push_back(&p);break;}
 return out;
}
// The list without one step. Steps that no longer fit without it go too.
inline std::vector<Step> without(const Model& now,std::vector<Step> steps,std::size_t index){
 if(index<steps.size())steps.erase(steps.begin()+static_cast<std::ptrdiff_t>(index));
 for(;;){const auto plan=replay(now,steps);if(plan.ok())return steps;steps.erase(steps.begin()+static_cast<std::ptrdiff_t>(plan.bad));}
}
// "1.5 GB", "500 MB", "119 GB". Windows counts 1024 MB in a GB, and so does this.
inline std::wstring sizeText(std::uint64_t bytes){
 const auto one=[](std::uint64_t v,std::uint64_t unit,const wchar_t* name){const auto tenths=(v*10+unit/2)/unit;auto s=std::to_wstring(tenths/10);if(tenths<1000&&tenths%10)s+=L"."+std::to_wstring(tenths%10);return s+L" "+name;};
 return bytes>=1024*GiB?one(bytes,1024*GiB,L"TB"):bytes>=GiB?one(bytes,GiB,L"GB"):bytes>=MiB?std::to_wstring(bytes/MiB)+L" MB":std::to_wstring(bytes/1024)+L" KB";
}
// What a technician types: "500", "500 MB", "1.5 GB", "1,5gb", "2 TB". A bare number is MB. Whole megabytes, rounded down; 0 when it is not a size.
// "20,000" can mean twenty or twenty thousand, so it is not taken.
inline std::uint64_t parseSize(const std::wstring& text){
 std::uint64_t whole=0,part=0,scale=1;int places=0;bool digits=false,point=false;std::wstring unit;
 for(const wchar_t c:text){
  if(c==L' '||c==0xA0)continue;
  if(c>=L'0'&&c<=L'9'){if(!unit.empty())return 0;digits=true;places+=point;if(!point){whole=whole*10+static_cast<unsigned>(c-L'0');if(whole>100000000)return 0;}else if(scale<1000){part=part*10+static_cast<unsigned>(c-L'0');scale*=10;}}
  else if((c==L'.'||c==L',')&&!point&&unit.empty())point=true;
  else unit+=c>=L'a'&&c<=L'z'?static_cast<wchar_t>(c-32):c;
 }
 if(whole&&places==3)return 0;
 const std::uint64_t mb=unit.empty()||unit==L"MB"||unit==L"M"?1:unit==L"GB"||unit==L"G"?1024:unit==L"TB"||unit==L"T"?1024*1024:0;
 return digits?(whole*mb+part*mb/scale)*MiB:0;
}
// One planned step in words. before is the disk just before that step.
inline std::wstring describe(const Model& before,const Step& s){
 const auto* p=partAt(before,s.start);const auto who=p?name(*p):std::wstring(L"partition");const auto letter=s.letter?std::wstring(1,s.letter)+L":":std::wstring();
 switch(s.what){
 case Do::Create:return L"New "+sizeText(s.bytes)+L" "+s.fs+(letter.empty()?L"":L" ("+letter+L")");
 case Do::Format:return L"Format "+who+L" as "+s.fs;
 case Do::Label:return s.label.empty()?L"Remove the name of "+who:L"Name "+who+L" \""+s.label+L"\"";
 case Do::Letter:return letter.empty()?L"Remove the letter of "+who:L"Give "+who+L" the letter "+letter;
 case Do::Shrink:return L"Shrink "+who+L" by "+sizeText(s.bytes);
 case Do::Extend:return L"Grow "+who+L" by "+sizeText(s.bytes);
 case Do::Delete:return L"Delete "+who;
 case Do::Clean:return L"Remove everything on this disk";
 case Do::Initialise:return s.style==Style::Mbr?L"Set up as MBR":L"Set up as GPT";
 }
 return {};
}
// Fixmere suggests: things worth fixing. fix is empty when it is only a remark.
struct Advice {std::wstring title,detail;std::vector<Step> fix;int level=1;};
inline std::vector<Advice> suggest(const Model& m){
 std::vector<Advice> out;if(!m.blocked.empty()||m.offline||m.readOnly)return out;
 if(m.style==Style::Raw){
  Step set;set.what=Do::Initialise;if(!refuse(m,set).empty())return out;
  const auto ready=blocks(after(m,set));if(ready.empty()||ready.back().kind!=Kind::Free)return out;
  Step make;make.start=ready.back().start;make.bytes=ready.back().length;make.fs=L"NTFS";make.label=L"Data";
  if(refuse(after(m,set),make).empty())out.push_back({L"Get this disk ready to use",L"One NTFS partition over the whole disk, set up as GPT.",{set,make},1});
  return out;
 }
 for(const auto& p:m.parts){
  if(p.kind==Kind::Data&&p.fs==L"NTFS"&&!p.locked){
   if(p.fsLength&&p.fsLength+64*MiB<p.length)out.push_back({name(p)+L" does not use its whole partition",std::to_wstring((p.length-p.fsLength)/MiB)+L" MB inside the partition is unused. This is common after a clone.",{},2});
   const auto room=down(freeAfter(m,p));if(room>=GiB){Step s;s.what=Do::Extend;s.start=p.start;s.bytes=room;if(refuse(m,s).empty())out.push_back({L"Use the free space for "+name(p),sizeText(room)+L" directly after it is not used.",{s},1});}
  }
  if(p.kind==Kind::Data&&p.start%4096)out.push_back({name(p)+L" is not aligned",L"It does not start on a 4 KB boundary, which can slow an SSD down. Making the partition again fixes this.",{},1});
  if(p.kind==Kind::Recovery&&p.used&&p.length-(std::min)(p.used,p.length)<250*MiB)out.push_back({L"Recovery is almost full",std::to_wstring((p.length-(std::min)(p.used,p.length))/MiB)+L" MB is free. Some Windows updates need 250 MB.",{},2});
 }
 return out;
}
}
