// The safety rules around applying a partition plan, with a made-up disk. No real disk is opened and no Windows disk service is used.
#define UNICODE
#define _UNICODE
#define IMAGE_UI_START_TEST
#define FIXMERE_READ_ONLY_UI
#pragma warning(disable:4505)
#include "../src/disk_image_clone.cpp"
#include <iostream>
#undef assert
#define assert(x) do{if(!(x)){std::cerr<<"FAIL line "<<__LINE__<<": " #x "\n";std::exit(1);}}while(0)
using namespace partition;
int main(){
 Drive usb;usb.number=3;usb.model=L"Stick";usb.identity=L"A";usb.layout=L"0";usb.now.bytes=30*GiB;
 Step init;init.what=Do::Initialise;init.style=Style::Mbr;Step make;make.start=MiB;make.bytes=GiB;make.fs=L"NTFS";make.label=L"One";make.letter=L'K';Step grow;grow.what=Do::Extend;grow.start=MiB;grow.bytes=GiB;const std::vector<Step> steps={init,make,grow};
 std::vector<Drive> pc;int acts=0,version=0;
 const auto reset=[&]{Drive other=usb;other.number=0;other.identity=L"PC";other.now.running=true;pc={other,usb};acts=0;version=0;};
 Engine e;e.read=[&]{return pc;};e.act=[&](const Drive& d,const Step& s){assert(d.number==3&&d.identity==L"A");++acts;pc[1].now=after(pc[1].now,s);pc[1].layout=std::to_wstring(++version);return std::wstring();};
 reset();auto o=run(usb,steps,e);assert(o.ok()&&o.done==3&&acts==3&&pc[1].now.parts.size()==1&&pc[1].now.parts[0].length==2*GiB);
 // Another disk under the same number, an unplugged disk, a changed layout, another size: nothing is written.
 reset();pc[1].identity=L"B";o=run(usb,steps,e);assert(!o.ok()&&!o.done&&!acts);reset();pc.pop_back();assert(!run(usb,steps,e).ok()&&!acts);reset();pc[1].layout=L"x";o=run(usb,steps,e);assert(o.error.find(L"Nothing was changed")!=std::wstring::npos&&!acts);reset();pc[1].now.bytes=GiB;assert(!run(usb,steps,e).ok()&&!acts);
 // A plan that no longer fits is refused as a whole, before its first step.
 reset();auto wrong=steps;wrong[2].bytes=90*GiB;o=run(usb,wrong,e);assert(!o.ok()&&o.error.find(L"Step 3")!=std::wstring::npos&&!acts);reset();pc[1].now.running=true;assert(!run(usb,steps,e).ok()&&!acts);
 // Stopping, a failing step, a disk that vanishes, a success that is not one, an unreadable list.
 reset();e.before=[](std::size_t i){return i<1;};o=run(usb,steps,e);assert(o.stopped&&!o.ok()&&o.done==1&&acts==1);e.before={};
 const auto act=e.act;reset();e.act=[&](const Drive& d,const Step& s){return s.what==Do::Create?std::wstring(L"No."):act(d,s);};o=run(usb,steps,e);assert(o.done==1&&o.error==L"No."&&acts==1);
 reset();e.act=[&](const Drive& d,const Step& s){auto r=act(d,s);if(s.what==Do::Create)pc.pop_back();return r;};o=run(usb,steps,e);assert(o.done==1&&acts==2&&o.error.find(L"disappeared")!=std::wstring::npos);
 reset();e.act=[&](const Drive&,const Step&){++acts;return std::wstring();};o=run(usb,steps,e);assert(!o.done&&acts==1&&o.error.find(L"not look as planned")!=std::wstring::npos);
 reset();e.act=act;int reads=0;e.read=[&]{if(++reads==2)throw std::runtime_error("x");return pc;};o=run(usb,steps,e);assert(!o.ok()&&!o.done&&acts==1);
 // What counts as "as planned": Windows' own reserve and a few MB of rounding do, another letter or file system does not.
 reset();const auto good=replay(usb.now,steps).result;auto seen=good;seen.parts[0].length-=4*MiB;assert(matches(good,seen));seen.parts[0].length-=8*MiB;assert(!matches(good,seen));seen=good;seen.parts[0].letter=L'L';assert(!matches(good,seen));seen=good;seen.parts[0].fs=L"FAT32";assert(!matches(good,seen));Block msr;msr.kind=Kind::Msr;seen=good;seen.parts.push_back(msr);assert(matches(good,seen));
 {Step clean;clean.what=Do::Clean;reset();pc[1].now.style=Style::Mbr;e=Engine{};e.read=[&]{return pc;};e.act=[&](const Drive&,const Step& s){pc[1].now=after(pc[1].now,s);if(s.what==Do::Clean)pc[1].now.style=Style::Mbr;pc[1].layout=std::to_wstring(++version);return std::wstring();};
  o=run(usb,{clean,init,make},e);assert(o.ok()&&o.done==3&&pc[1].now.parts.size()==1);} /* a USB stick is never blank after a clean: Windows writes an empty MBR */
 const auto text=record(usb,steps);assert(text.find(L"3. Grow One (K:) by 1 GB")!=std::wstring::npos&&text.find(L"30 GB")==std::wstring::npos&&text.find(L"32212254720 bytes")!=std::wstring::npos);
 std::cout<<"PASS partition engine rules: right disk, fresh reading before each step, whole plan checked first, stop, failure, unplugged, result checked\n";return 0;
}
