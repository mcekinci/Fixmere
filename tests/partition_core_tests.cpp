#undef NDEBUG
#include "../src/partition_core.hpp"
#include <cassert>
#include <iostream>
using namespace partition;
static Block part(Kind k,std::uint64_t mib,std::uint64_t size,const wchar_t* fs=L"",wchar_t letter=0,std::uint64_t used=0){Block b;b.kind=k;b.start=mib*MiB;b.length=b.fsLength=size*MiB;b.fs=fs;b.letter=letter;b.used=used*MiB;return b;}
static Step step(Do d,std::uint64_t at=0,std::uint64_t size=0,const wchar_t* fs=L"",const wchar_t* label=L"",wchar_t letter=0){Step s;s.what=d;s.start=at*MiB;s.bytes=size*MiB;s.fs=fs;s.label=label;s.letter=letter;return s;}
static bool has(const std::wstring& text,const wchar_t* word){return text.find(word)!=std::wstring::npos;}
int main(){
 {Model stick;stick.bytes=14*GiB;stick.style=Style::Mbr;Step set;set.what=Do::Initialise;assert(emptyDisk(stick)&&refuse(stick,set).empty()&&after(stick,set).style==Style::Gpt);Block b;b.kind=Kind::Data;b.start=MiB;b.length=GiB;stick.parts={b};assert(!emptyDisk(stick)&&!refuse(stick,set).empty());} /* Windows leaves an empty MBR on a removable disk */
 // A Windows disk: EFI, reserve, Windows, Recovery, then 100 GB free.
 Model pc;pc.bytes=300*GiB;pc.style=Style::Gpt;pc.running=true;
 pc.parts={part(Kind::Efi,1,200,L"FAT32"),part(Kind::Msr,201,16),part(Kind::Data,217,150000,L"NTFS",L'C',90000),part(Kind::Recovery,150217,800,L"NTFS",0,700),part(Kind::Data,151017,50000,L"NTFS",L'D',1000)};
 pc.parts[0].startsPc=true;pc.parts[2].windows=pc.parts[2].pageFile=true;
 {const auto all=blocks(pc);assert(all.size()==6&&all[5].kind==Kind::Free&&all[5].start==201017*MiB&&all[5].end()==usableEnd(pc));for(std::size_t i=1;i<all.size();++i)assert(all[i].start>=all[i-1].end());}
 // Nothing destructive ever reaches the running Windows, its boot files, its recovery or the whole disk.
 for(auto at:{1,201,217,150217})for(auto d:{Do::Delete,Do::Format})assert(!refuse(pc,step(d,at,0,L"NTFS")).empty());
 assert(!refuse(pc,step(Do::Clean)).empty()&&!refuse(pc,step(Do::Initialise)).empty()&&!refuse(pc,step(Do::Letter,217,0,L"",L"",L'X')).empty());
 assert(refuse(pc,step(Do::Delete,151017)).empty()&&refuse(pc,step(Do::Label,217,0,L"",L"System")).empty());
 {auto page=pc;page.parts[4].pageFile=true;assert(has(refuse(page,step(Do::Delete,151017)),L"page file"));}
 // Growing names what is in the way, and stops at the real end of the free space.
 assert(has(refuse(pc,step(Do::Extend,217,1024)),L"Recovery is in the way"));
 {const auto room=freeAfter(pc,pc.parts[4])/MiB;assert(refuse(pc,step(Do::Extend,151017,room)).empty()&&has(refuse(pc,step(Do::Extend,151017,room+1)),L"only"));
  const auto grown=after(pc,step(Do::Extend,151017,room));assert(blocks(grown).size()==5&&grown.parts[4].end()==usableEnd(pc));}
 // Shrinking respects the files and what Windows reports.
 assert(refuse(pc,step(Do::Shrink,217,50000)).empty()&&!refuse(pc,step(Do::Shrink,217,60000)).empty()&&!refuse(pc,step(Do::Shrink,217,150000)).empty()&&!refuse(pc,step(Do::Shrink,217,999999)).empty());
 {auto known=pc;known.parts[2].reclaimable=1000*MiB;assert(refuse(known,step(Do::Shrink,217,1000)).empty()&&has(refuse(known,step(Do::Shrink,217,1001)),L"only 1000 MB"));assert(!refuse(after(known,step(Do::Shrink,217,1000)),step(Do::Shrink,217,1)).empty());}
 {auto locked=pc;locked.parts[4].locked=true;for(auto d:{Do::Shrink,Do::Extend,Do::Label,Do::Letter})assert(has(refuse(locked,step(d,151017,100)),L"BitLocker"));}
 {auto fat=pc;fat.parts[4].fs=L"exFAT";assert(has(refuse(fat,step(Do::Shrink,151017,100)),L"Only NTFS"));fat.parts[4].fs.clear();assert(has(refuse(fat,step(Do::Extend,151017,100)),L"Format it first"));}
 // Letters and free-space edges.
 assert(has(refuse(pc,step(Do::Letter,151017,0,L"",L"",L'C')),L"in use")&&refuse(pc,step(Do::Letter,151017,0,L"",L"",L'D')).empty()&&refuse(pc,step(Do::Letter,151017)).empty());
 assert(refuse(pc,step(Do::Create,201017,1000,L"NTFS",L"New",L'E')).empty()&&!refuse(pc,step(Do::Create,201016,1000,L"NTFS")).empty()&&!refuse(pc,step(Do::Create,201017,0,L"NTFS")).empty()&&has(refuse(pc,step(Do::Create,201017,1000,L"NTFS",L"",L'D')),L"in use"));
 {auto huge=step(Do::Create,201017,1000,L"NTFS");huge.bytes=UINT64_MAX/MiB*MiB;assert(!refuse(pc,huge).empty());huge.start=huge.bytes;assert(!refuse(pc,huge).empty());} /* no overflow */
 // File system limits.
 assert(badFormat(L"FAT32",32*GiB,512).empty()&&!badFormat(L"FAT32",32*GiB+MiB,512).empty()&&badFormat(L"FAT32",100*MiB,512).empty()&&!badFormat(L"FAT32",100*MiB,4096).empty()&&!badFormat(L"ReFS",GiB,512).empty());
 assert(badLabel(L"exFAT",L"TWELVE CHARS").size()&&badLabel(L"NTFS",L"TWELVE CHARS").empty()&&!badLabel(L"NTFS",L"a:b").empty());
 // A USB disk from clean to ready, and a plan that breaks when a step in it is taken out.
 Model usb;usb.bytes=64*GiB;usb.style=Style::Mbr;usb.parts={part(Kind::Data,1,60000,L"exFAT",L'E',5)};
 {std::vector<Step> steps={step(Do::Clean),step(Do::Initialise),step(Do::Create,16,20000,L"NTFS",L"Tools",L'E'),step(Do::Create,20016,20000,L"exFAT",L"Files")};
  const auto plan=replay(usb,steps);assert(plan.ok()&&plan.result.style==Style::Gpt&&plan.result.parts.size()==3&&plan.result.parts[0].kind==Kind::Msr&&plan.result.parts[0].end()==16*MiB&&blocks(plan.result).size()==4);
  assert(usb.parts.size()==1&&lost(usb,steps).size()==1&&lost(usb,{step(Do::Label,1)}).empty());
  steps.erase(steps.begin()+1);const auto broken=replay(usb,steps);assert(!broken.ok()&&broken.bad==1&&has(broken.why,L"not set up")&&broken.result.parts.empty());}
 // MBR: four partitions, 2 TB, extended partitions.
 {Model big;big.bytes=4096*GiB;big.style=Style::Mbr;assert(usableEnd(big)==2048*GiB);big.logical=4096;assert(usableEnd(big)==4096*GiB-MiB);
  for(int i=0;i<4;++i)big.parts.push_back(part(Kind::Data,1+i*100,100,L"NTFS"));assert(has(refuse(big,step(Do::Create,500,100,L"NTFS")),L"four"));big.parts.pop_back();assert(refuse(big,step(Do::Create,500,100,L"NTFS")).empty());big.extended=true;assert(!refuse(big,step(Do::Create,500,100,L"NTFS")).empty());}
 // Whole-disk blocks win over everything.
 for(int i=0;i<3;++i){auto m=usb;if(i==0)m.blocked=L"Dynamic disk";else if(i==1)m.offline=true;else m.readOnly=true;for(auto d:{Do::Create,Do::Format,Do::Label,Do::Letter,Do::Shrink,Do::Extend,Do::Delete,Do::Clean,Do::Initialise})assert(!refuse(m,step(d,1,100,L"NTFS")).empty());}
 {Model tiny;tiny.bytes=MiB;tiny.style=Style::Gpt;assert(blocks(tiny).empty()&&usableEnd(tiny)==0);Model raw=usb;raw.style=Style::Raw;assert(blocks(raw).empty());}
 // Suggestions: only fixes that can run, and none for a disk that is off limits.
 {const auto s=suggest(pc);bool grow=false,recovery=false;for(const auto& a:s){grow=grow||has(a.title,L"(D:)");recovery=recovery||has(a.title,L"Recovery");assert(replay(pc,a.fix).ok());}assert(grow&&recovery&&s.size()==2);
  auto clone=pc;clone.parts[4].fsLength=1000*MiB;clone.parts[4].start+=512;assert(suggest(clone).size()>=3);clone.blocked=L"x";assert(suggest(clone).empty());}
 { /* wording, sizes and taking one step back out */
  assert(parseSize(L"500")==500*MiB&&parseSize(L"1.5 GB")==1536*MiB&&parseSize(L"1,5gb")==1536*MiB&&parseSize(L"2 TB")==2048*GiB);
  assert(!parseSize(L"")&&!parseSize(L"GB")&&!parseSize(L"5 GB 3")&&!parseSize(L"-5")&&!parseSize(L"12 kg")&&!parseSize(L"20,000 MB")&&!parseSize(L"1.500 GB")&&parseSize(L"0.125 GB")==128*MiB&&!parseSize(L"99999999999"));
  assert(sizeText(500*MiB)==L"500 MB"&&sizeText(1536*MiB)==L"1.5 GB"&&sizeText(100*GiB)==L"100 GB"&&sizeText(2048*GiB)==L"2 TB"&&sizeText(17408)==L"17 KB");
  Model raw;raw.bytes=100*GiB;const auto ready=suggest(raw);assert(ready.size()==1&&ready[0].fix.size()==2);const auto made=replay(raw,ready[0].fix);
  assert(made.ok()&&made.result.parts.size()==2&&made.result.parts[1].fs==L"NTFS"&&blocks(made.result).size()==2); /* the whole disk is used */
  assert(describe(raw,ready[0].fix[0])==L"Set up as GPT"&&describe(after(raw,ready[0].fix[0]),ready[0].fix[1]).rfind(L"New ",0)==0);
  assert(without(raw,ready[0].fix,0).empty()&&without(raw,ready[0].fix,1).size()==1&&without(raw,ready[0].fix,9).size()==2); /* without the set-up the partition cannot be made either */
  raw.readOnly=true;assert(suggest(raw).empty());
  Model old;old.bytes=100*GiB;old.style=Style::Mbr;old.extended=true;Block b;b.kind=Kind::Data;b.start=MiB;b.length=GiB;b.fs=L"NTFS";old.parts={b};
  Step s;s.start=MiB;for(const auto what:{Do::Delete,Do::Shrink,Do::Extend}){s.what=what;s.bytes=MiB;assert(!refuse(old,s).empty());}s.what=Do::Clean;assert(refuse(old,s).empty());
 }
 std::cout<<"PASS partition rules: running Windows protected, free space, grow and shrink limits, file systems, letters, MBR and GPT limits, plan replay, losses and suggestions\n";
}
