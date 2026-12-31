#define UNICODE
#define _UNICODE
#include <windows.h>
static HANDLE rejectDirectFromSecondBlock=INVALID_HANDLE_VALUE;
static DWORD directReadError=ERROR_SUCCESS;
static BOOL WINAPI testReadFile(HANDLE file,void* data,DWORD bytes,DWORD* got,OVERLAPPED* at){
 if(rejectDirectFromSecondBlock!=INVALID_HANDLE_VALUE&&file==rejectDirectFromSecondBlock&&at&&(at->Offset||at->OffsetHigh)){SetLastError(directReadError);return FALSE;}
 return ReadFile(file,data,bytes,got,at);
}
#define ReadFile testReadFile
#define IMAGE_ENGINE_TEST
#include "../src/disk_image_clone.cpp"
#undef ReadFile
#include "../src/disk_clone_engine.hpp"
#include "../src/disk_image_source.hpp"
#include <fstream>
#include <iostream>
#include <future>

using namespace image;
static unsigned cases=0;
static void check(bool value,const char*reason){if(!value)throw std::runtime_error(reason);}
static void writeBytes(const fs::path&p,const std::vector<BYTE>&data){std::ofstream f(p,std::ios::binary);f.write(reinterpret_cast<const char*>(data.data()),data.size());check(bool(f),"fixture write failed");}
static std::vector<BYTE>readBytes(const fs::path&p){std::ifstream f(p,std::ios::binary);return std::vector<BYTE>(std::istreambuf_iterator<char>(f),{});}
static void noPartial(const fs::path&root){for(auto&e:fs::directory_iterator(root))check(e.path().filename().wstring().find(L".fixmere-partial-")==std::wstring::npos,"partial file was left behind");}
static void passed(const char*name){++cases;std::cout<<"PASS "<<name<<'\n';}
int wmain(int argc,wchar_t**argv){try{
 check(image::sizeLabel(999960000ull)==L"1.0 GB"&&image::sizeLabel(999960000000ull)==L"1.0 TB"&&image::sizeLabel(999940000ull)==L"999.9 MB","a size that rounds to 1000.0 of a unit prints in the next unit");
 {
  const auto first=reinterpret_cast<HANDLE>(1),second=reinterpret_cast<HANDLE>(2);
  const auto extents=[&](HANDLE file) -> std::vector<DWORD> {
   return file==first?std::vector<DWORD>{2}:file==second?std::vector<DWORD>{3,7}:std::vector<DWORD>{};
  };
  check(physical::imageDiskConflict({first,second},7,extents)==physical::ImageDiskConflict::OnDestination,
        "restore is blocked if any image part uses an extent on the destination");
  check(physical::imageDiskConflict({first,second},5,extents)==physical::ImageDiskConflict::None,
        "an image with all extents on other disks is safe");
  check(physical::imageDiskConflict({first,nullptr},5,extents)==physical::ImageDiskConflict::Unknown,
        "restore is blocked when an image part cannot be mapped to disk extents");
  passed("every image part must map to physical disks outside the restore destination");
 }
 check(argc==2,"test workspace argument required");fs::path base=fullPath(argv[1]);const auto parent=base.parent_path();const bool scratch=parent.parent_path().filename()==L"build";
 check((parent.filename()==L"build"||scratch)&&base.filename().wstring().find(L"ImageEngineTests-")==0,"tests must use a dedicated ImageEngineTests-* build workspace");base/=L"Run-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());fs::create_directories(base);
 {// Live clone, second pass: both disks are read side by side; every failure stops as it did when they were read in turn.
  constexpr size_t Bytes=5*4*1024*1024;
  struct Disks {std::vector<BYTE> source=std::vector<BYTE>(Bytes),target=std::vector<BYTE>(Bytes,0x5a);diskclone::State a{"src",0,Bytes,512,512,false,false,true,"MBR"},b{"dst",1,Bytes,512,512,true,false,false,"MBR"};
   std::atomic<bool> cancel{false},second{false};std::atomic<unsigned> sourceReads{0},targetReads{0};DWORD delay=0;int fault=0;
   Disks(){for(size_t i=0;i<Bytes;++i)source[i]=BYTE(i*7+i/4096);std::fill_n(source.begin(),512,BYTE(0));source[450]=7;source[454]=8;source[458]=64;source[510]=0x55;source[511]=0xaa;}
   diskclone::Outcome run(){
    diskclone::Endpoint s{[this]{return a;},[this](uint64_t at,void*p,size_t n)->size_t{if(second&&n>512){Sleep(delay);if(++sourceReads==2&&fault==1)return 0;}memcpy(p,source.data()+at,n);if(second&&n>512&&fault==2&&at)static_cast<BYTE*>(p)[9]^=1;return n;},nullptr,nullptr},
     d{[this]{return b;},[this](uint64_t at,void*p,size_t n)->size_t{if(second&&n>512){Sleep(delay);if(++targetReads==2&&fault==3)return n-1;if(targetReads==2&&fault==4)cancel=true;}memcpy(p,target.data()+at,n);if(second&&n>512&&fault==5&&at)static_cast<BYTE*>(p)[9]^=1;return n;},[this](uint64_t at,const void*p,size_t n){memcpy(target.data()+at,p,n);return n;},[this]{second=true;return true;}};
    return diskclone::clone<Sha256>(s,d,a,b,cancel,[](uint64_t,uint64_t,unsigned){},true);}};
  {Disks t;t.delay=60;const auto from=GetTickCount64();auto r=t.run();const auto took=GetTickCount64()-from;check(r.success&&t.target==t.source&&t.sourceReads==5&&t.targetReads==5,"a live clone compares every chunk of both disks");
   check(took<5*2*60,"the second pass takes about as long as the slower disk, not both added");}
  const wchar_t* said[]{L"Source verification read failed",L"differs from the reviewed source",L"read-back failed or was short",L"Cancelled",L"differs from the reviewed source"};
  for(int fault=1;fault<=5;++fault){Disks t;t.fault=fault;auto r=t.run();check(!r.success&&r.incomplete&&r.cancelled==(fault==4)&&r.message.find(said[fault-1])!=std::wstring::npos,"a failed second pass keeps its own message and the incomplete warning");}
  passed("live clone reads both disks at once in its second pass");
 }
 {
  unsigned reads=0;
  auto raw=[&](uint64_t,void* p,size_t n){memset(p,++reads==1?1:2,n);return n;};
  auto frozen=diskclone::stableBootStore(raw,512,4096);
  std::array<BYTE,512> block{};
  check(frozen.read(512,block.data(),block.size())==block.size()&&block.front()==2&&reads==4,
        "a changing boot store is retried, then served from the stable copy");
  reads=0;
  auto changing=[&](uint64_t,void* p,size_t n){memset(p,++reads,n);return n;};
  bool refused=false;
  try{diskclone::stableBootStore(changing,0,512);}
  catch(const std::runtime_error& e){refused=std::string(e.what()).find("EFI partition")!=std::string::npos;}
  check(refused&&reads==10,"a changing boot store fails after five pairs of reads");
  passed("boot store retries and refuses unstable data");
 }
 {// A successful offset-zero probe does not guarantee that a later unbuffered read will be supported.
  const auto source=base/L"late-direct.img";
  const std::vector<BYTE> bytes(Chunk+4096,0x3a);
  writeBytes(source,bytes);
  auto capture=[&](const wchar_t*name,DWORD error){
   Hooks hooks;hooks.reopen=[](HANDLE file){return rejectDirectFromSecondBlock=reopenUncached(file);};
   directReadError=error;std::atomic<bool> cancel{false};Progress progress;
   auto result=copy(source.wstring(),(base/name).wstring(),cancel,progress,hooks);
   const bool opened=rejectDirectFromSecondBlock!=INVALID_HANDLE_VALUE;
   rejectDirectFromSecondBlock=INVALID_HANDLE_VALUE;
   check(opened,"test fixture must be able to open the unbuffered handle");
   return result;
  };
  const auto fallback=capture(L"late-fallback.img",ERROR_INVALID_PARAMETER);
  check(fallback.success&&readBytes(base/L"late-fallback.img")==bytes&&fallback.message.find(L"through Windows' file cache")!=std::wstring::npos,
        "a later unsupported direct read must use the same file's buffered handle and report it");
  const auto failed=capture(L"late-crc.img",ERROR_CRC);
  check(!failed.success&&failed.error==ERROR_CRC&&!fs::exists(base/L"late-crc.img"),"a direct media CRC error must fail verification");
  noPartial(base);passed("late direct-read capability fallback preserves bytes and real media errors");
 }
 {std::vector<uint8_t> disk(wimg::ChunkBytes*9,0);for(size_t i=0;i<disk.size();++i)if(i/wimg::ChunkBytes!=3)disk[i]=uint8_t(i/wimg::ChunkBytes==5?(i*2654435761u)>>13:(i%97)*3); // chunk 3 zero, chunk 5 hard to compress
  auto build=[&](size_t threads,int level){wimg::testThreads()=threads;std::vector<uint8_t> out;wimg::Writer w([&](const void*p,size_t n){auto b=static_cast<const uint8_t*>(p);out.insert(out.end(),b,b+n);},disk.size(),512,L"fixture",L"",level);w.add(disk.data(),disk.size());uint8_t sha[32]{};w.finish(sha,0);wimg::testThreads()=0;return out;};
  for(int level:{wimg::Low,wimg::Medium,wimg::High}){const auto one=build(1,level),four=build(8,level);check(one.size()==four.size()&&std::equal(one.begin()+wimg::HeaderBytes,one.end(),four.begin()+wimg::HeaderBytes),"eight compression workers must write the same image bytes as one");
   wimg::Reader r([&](uint64_t at,void*p,size_t n){if(at+n>four.size())return false;memcpy(p,four.data()+at,n);return true;},four.size());std::vector<uint8_t> back(disk.size());r.read(0,back.data(),back.size());check(back==disk,"a multi-threaded image decodes to the original disk");}
  {size_t sizes[3]{};int k=0;for(int level:{wimg::Low,wimg::Medium,wimg::High}){const auto img=build(1,level);sizes[k++]=img.size(); // each level stores its own method; the zero chunk stays Zero
    wimg::Header h;memcpy(&h,img.data(),sizeof(h));check(h.version==(level==wimg::Low?4u:1u),"only Low images need version 4, so older Fixmere still opens Medium and High");
    wimg::Trailer t;memcpy(&t,img.data()+img.size()-sizeof(t),sizeof(t));for(uint64_t i=0;i<t.chunks;++i){wimg::Entry e;memcpy(&e,img.data()+t.indexOffset+i*sizeof(e),sizeof(e));
     check(e.method==(i==3?wimg::Zero:wimg::methodFor(level)),"a chunk is stored with the method of the chosen level");}}
   check(sizes[0]>sizes[1]&&sizes[1]>sizes[2],"Low is larger than Medium, and High is smaller");}
  {std::vector<uint8_t> v(1000);for(size_t i=0;i<v.size();++i)v[i]=uint8_t(i*131+7);for(size_t off:{0,1,3})for(size_t n:{0,1,7,8,9,63,64,997}){uint32_t c=~0u;for(size_t i=0;i<n;++i){c^=v[off+i];for(int k=0;k<8;++k)c=(c>>1)^(0xedb88320u&uint32_t(-int(c&1)));}
    check(wimg::crc32(v.data()+off,n)==~c,"slicing-by-8 crc32 equals the bitwise reference");}check(wimg::crc32("123456789",9)==0xcbf43926u,"crc32 check value");}
  passed("Low, Medium and High write their own methods, byte-identical across worker counts, and decode to the source");
  {const auto img=build(8,wimg::Medium);auto at=[&img](uint64_t o,void*p,size_t n){if(o+n>img.size())return false;memcpy(p,img.data()+o,n);return true;};
   {wimg::Reader r(at,img.size());r.ahead=2;for(uint64_t i=0;i<8;++i)r.chunk(i);check(r.workerStarts()==2,"eight chunks reuse two read-ahead workers");}
   for(int k=0;k<200;++k){wimg::Reader r(at,img.size());r.ahead=3;r.chunk(0);r.chunk(1);} // the second batch is still decoding when the reader goes
   passed("a reader destroyed while chunks decode ahead joins its workers (200 times)");}}
 {uint32_t seed=7;auto rnd=[&]{seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
  for(int mix=0;mix<12;++mix){const size_t chunks=1+rnd()%12,tail=rnd()%2?512*(1+rnd()%100):0;const uint64_t diskBytes=(chunks-(tail?1:0))*uint64_t(wimg::ChunkBytes)+tail;
   std::vector<uint8_t> disk(size_t(diskBytes),0),img;wimg::Writer w([&](const void*p,size_t n){auto b=static_cast<const uint8_t*>(p);img.insert(img.end(),b,b+n);},diskBytes,512,L"mix",L"",mix%3?wimg::Medium:wimg::NoCompression,{},true);
   for(size_t i=0;i<chunks;++i){const size_t n=size_t(std::min<uint64_t>(wimg::ChunkBytes,diskBytes-i*uint64_t(wimg::ChunkBytes)));uint8_t*c=disk.data()+i*size_t(wimg::ChunkBytes);const char kind="zturt"[rnd()%5]; // zero, text, unused, random
    if(kind=='u'){w.skip(n);continue;}if(kind=='t')for(size_t j=0;j<n;++j)c[j]=uint8_t('a'+(j*7+i)%26);if(kind=='r')for(size_t j=0;j+4<=n;j+=4){const uint32_t x=rnd();memcpy(c+j,&x,4);}w.add(c,n);}
   uint8_t sha[32]{};w.finish(sha,0);
   auto at=[&img](uint64_t o,void*p,size_t n){if(o+n>img.size())return false;memcpy(p,img.data()+o,n);return true;};
   auto same=[&](wimg::Reader&r,uint64_t i){auto&c=r.chunk(i);return c.size()==r.chunkSize(i)&&!memcmp(c.data(),disk.data()+i*size_t(wimg::ChunkBytes),c.size());};
   for(size_t ahead:{size_t(1),size_t(3),size_t(8)}){wimg::Reader r(at,img.size());r.ahead=ahead;
    for(int pass=0;pass<2;++pass)for(uint64_t i=0;i<chunks;++i)check(same(r,i),"read-ahead delivers each chunk's bytes in order, twice over");
    for(uint64_t i=0;i<chunks;++i)if(!r.unusedChunk(i))check(same(r,i),"read-ahead over the used chunks only (the version 3 verify order)");
    for(uint64_t i=chunks;i-->0;)check(same(r,i),"backward reads after read-ahead");
    for(int k=0;k<20;++k)check(same(r,rnd()%chunks),"random reads after a sequential run");
    std::vector<uint8_t> all(disk.size());check(r.read(0,all.data(),all.size())==all.size()&&all==disk,"Reader::read with read-ahead");}
   {wimg::Reader r(at,img.size());uint64_t k=chunks;for(uint64_t i=0;i<chunks;++i)if(r.index[size_t(i)].stored)k=i;if(k==chunks)continue; // damage the last stored chunk
    auto bad=img;bad[size_t(r.index[size_t(k)].offset+r.index[size_t(k)].stored/2)]^=0x40;const uint64_t cut=r.index[size_t(k)].offset,indexAt=r.trailer.indexOffset;
    auto firstFailure=[&](wimg::Reader&x,std::string&why){for(uint64_t i=0;i<chunks;++i){bool ok=false;try{ok=same(x,i);}catch(const std::exception&e){why=e.what();return i;}check(ok,"chunks before the failure are delivered intact");}return uint64_t(chunks);};
    for(size_t ahead:{size_t(0),size_t(8)}){std::string why;
     {wimg::Reader x([&bad](uint64_t o,void*p,size_t n){if(o+n>bad.size())return false;memcpy(p,bad.data()+o,n);return true;},bad.size());x.ahead=ahead;
      check(firstFailure(x,why)==k&&why.find("chunk "+std::to_string(k)+" ")!=std::string::npos,"a damaged chunk is reported at that chunk, by number");}
     {wimg::Reader x([&](uint64_t o,void*p,size_t n){if(o+n>cut&&o<indexAt)return false;memcpy(p,img.data()+o,n);return true;},img.size());x.ahead=ahead; // short reads from the damaged chunk's data on
      check(firstFailure(x,why)==k,"a read error mid-image is reported at its chunk");}}}}
  passed("read-ahead decode equals serial decode for 12 chunk mixes; damage and read errors stop at the right chunk");}
 const auto source=base/L"source.img";std::vector<BYTE>bytes(Chunk*2+73);for(size_t i=0;i<bytes.size();++i)bytes[i]=BYTE((i*29+17)%251);writeBytes(source,bytes);std::atomic<bool>cancel{false};Progress progress;
 auto run=[&](const wchar_t*name,Hooks hooks={}){return copy(source.wstring(),(base/name).wstring(),cancel,progress,hooks);};
 auto normal=run(L"normal.img");check(normal.success&&normal.bytes==bytes.size()&&normal.sha256.size()==64,"normal image copy failed");check(readBytes(base/L"normal.img")==bytes,"normal data mismatch");passed("byte-for-byte image copy and read-back verification");
 auto abc=base/L"abc.img";writeBytes(abc,{'a','b','c'});auto abcResult=copy(abc.wstring(),(base/L"abc-copy.img").wstring(),cancel,progress);check(abcResult.success&&abcResult.sha256==L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","SHA-256 known-answer mismatch");passed("SHA-256 abc known answer");
 auto empty=base/L"empty.img";writeBytes(empty,{});auto emptyResult=copy(empty.wstring(),(base/L"empty-copy.img").wstring(),cancel,progress);check(emptyResult.success&&emptyResult.sha256==L"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","empty image hash mismatch");passed("zero-byte image and known hash");
 auto existing=run(L"normal.img");check(!existing.success&&readBytes(base/L"normal.img")==bytes,"existing destination overwritten");passed("existing destination never overwritten");
 auto alias=copy(source.wstring(),source.wstring(),cancel,progress);check(!alias.success&&readBytes(source)==bytes,"source/destination alias damaged source");passed("same-file destination rejected");
 auto hard=base/L"hardlink.img";if(CreateHardLinkW(hard.c_str(),source.c_str(),nullptr)){auto hardResult=copy(source.wstring(),hard.wstring(),cancel,progress);check(!hardResult.success&&readBytes(source)==bytes,"hard-link alias damaged source");passed("hard-link destination rejected without overwriting");}else throw std::runtime_error("test filesystem does not support hard-link alias test");
 Hooks shortRead;shortRead.read=[](HANDLE h,void*b,DWORD n,DWORD*got){return ReadFile(h,b,n/2,got,nullptr);};auto sr=run(L"short-read.img",shortRead);check(!sr.success&&!fs::exists(base/L"short-read.img"),"short source read was accepted");noPartial(base);passed("short source read rejected and partial removed");
 Hooks failedRead;unsigned reads=0;failedRead.read=[&](HANDLE h,void*b,DWORD n,DWORD*got){if(reads++){SetLastError(ERROR_CRC);return FALSE;}return ReadFile(h,b,n,got,nullptr);};auto fr=run(L"failed-read.img",failedRead);check(!fr.success&&fr.error==ERROR_CRC&&!fs::exists(base/L"failed-read.img"),"read failure was accepted");noPartial(base);passed("mid-copy source failure removes partial");
 Hooks partialWrite;partialWrite.write=[](HANDLE h,const void*b,DWORD n,DWORD*got){return WriteFile(h,b,std::max<DWORD>(1,n/3),got,nullptr);};auto pw=run(L"partial-write.img",partialWrite);check(pw.success&&readBytes(base/L"partial-write.img")==bytes,"partial writes were not completed");passed("successful short destination writes retried correctly");
 Hooks zeroWrite;zeroWrite.write=[](HANDLE,const void*,DWORD,DWORD*got){*got=0;return TRUE;};auto zw=run(L"zero-write.img",zeroWrite);check(!zw.success&&!fs::exists(base/L"zero-write.img"),"zero-byte write caused success/hang");noPartial(base);passed("zero-byte destination write fails without hanging");
 {static int failures;failures=0;Hooks flaky;flaky.retryDelay=1;flaky.write=[](HANDLE h,const void*b,DWORD n,DWORD*got){if(++failures==3||failures==4){SetLastError(ERROR_SEM_TIMEOUT);return FALSE;}return WriteFile(h,b,n,got,nullptr);};
  auto fl=run(L"flaky-write.img",flaky);check(fl.success&&readBytes(base/L"flaky-write.img")==bytes,"two failed writes in a row are retried from the same offset and the image is exact");noPartial(base);passed("write retry");
  failures=-100;Hooks broken;broken.retryDelay=1;broken.write=[](HANDLE,const void*,DWORD,DWORD*){++failures;SetLastError(ERROR_SEM_TIMEOUT);return FALSE;};
  auto br=run(L"broken-write.img",broken);check(!br.success&&br.error==ERROR_SEM_TIMEOUT&&failures==-96&&!fs::exists(base/L"broken-write.img"),"a write that keeps failing stops after 3 retries");noPartial(base);passed("write retry limit");}
 Hooks failedWrite;failedWrite.write=[](HANDLE,const void*,DWORD,DWORD*){SetLastError(ERROR_DISK_FULL);return FALSE;};auto fw=run(L"failed-write.img",failedWrite);check(!fw.success&&fw.error==ERROR_DISK_FULL&&!fs::exists(base/L"failed-write.img"),"write error ignored");noPartial(base);passed("destination full/write failure removes partial");
 Hooks lowSpace;lowSpace.freeSpace=[](const fs::path&){return 0ULL;};auto ls=run(L"low-space.img",lowSpace);check(!ls.success&&ls.error==ERROR_DISK_FULL&&!fs::exists(base/L"low-space.img"),"capacity check failed");noPartial(base);passed("insufficient free space rejected before partial creation");
 cancel=true;auto cb=run(L"cancel-before.img");check(!cb.success&&cb.cancelled&&!fs::exists(base/L"cancel-before.img"),"pre-cancel ignored");cancel=false;noPartial(base);passed("cancellation before copy leaves no destination");
 Hooks cancelMid;cancelMid.read=[&](HANDLE h,void*b,DWORD n,DWORD*got){BOOL ok=ReadFile(h,b,n,got,nullptr);cancel=true;return ok;};auto cm=run(L"cancel-mid.img",cancelMid);check(!cm.success&&cm.cancelled&&!fs::exists(base/L"cancel-mid.img"),"mid-copy cancel ignored");cancel=false;noPartial(base);passed("mid-copy cancellation removes partial");
 Hooks cancelVerify;cancelVerify.beforeVerify=[&](HANDLE){cancel=true;};auto cv=run(L"cancel-verify.img",cancelVerify);check(!cv.success&&cv.cancelled&&!fs::exists(base/L"cancel-verify.img"),"verify cancel ignored");cancel=false;noPartial(base);passed("verification cancellation removes partial");
 Hooks corrupt;corrupt.beforeVerify=[](HANDLE h){LARGE_INTEGER zero{};SetFilePointerEx(h,zero,nullptr,FILE_BEGIN);BYTE bad=0;DWORD n=0;check(WriteFile(h,&bad,1,&n,nullptr)&&n==1,"test corruption injection failed");};auto cr=run(L"corrupted.img",corrupt);check(!cr.success&&cr.error==ERROR_CRC&&!fs::exists(base/L"corrupted.img"),"destination hash mismatch accepted");noPartial(base);passed("destination corruption detected by read-back SHA-256");
 Hooks race;race.beforeVerify=[&](HANDLE){writeBytes(base/L"raced.img",{'k','e','e','p'});};auto rr=run(L"raced.img",race);check(!rr.success&&readBytes(base/L"raced.img")==std::vector<BYTE>({'k','e','e','p'}),"publish race overwrote existing file");noPartial(base);passed("destination publication race never overwrites winner");
 Hooks swapped;swapped.beforePublish=[&](const fs::path& partial){if(MoveFileW(partial.c_str(),(base/L"retained-verified.img").c_str()))writeBytes(partial,{'b','a','d'});};auto swappedResult=run(L"swap-at-publication.img",swapped);check(swappedResult.success&&readBytes(base/L"swap-at-publication.img")==bytes,"verified partial was replaced before publication");passed("publication retains the verified object under a replacement attempt");
 {Handle pin(CreateFileW(source.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr));check(pin.valid(),"source pin fixture failed");Hooks pinned;pinned.reviewedSource=pin.h;bool renamed=MoveFileW(source.c_str(),(base/L"replaced-source.img").c_str())!=FALSE;check(!renamed,"reviewed source could be replaced while pinned");auto pinnedResult=run(L"pinned-source-copy.img",pinned);check(pinnedResult.success&&readBytes(base/L"pinned-source-copy.img")==bytes,"worker did not use reviewed source handle");passed("worker duplicates the reviewed source object; replacement is denied");}
 auto directory=copy(base.wstring(),(base/L"directory.img").wstring(),cancel,progress);check(!directory.success&&!fs::exists(base/L"directory.img"),"directory source accepted");passed("directory source rejected");
 auto missing=copy((base/L"missing.img").wstring(),(base/L"missing-copy.img").wstring(),cancel,progress);check(!missing.success&&!fs::exists(base/L"missing-copy.img"),"missing source accepted");passed("missing source rejected");
 auto physicalTarget=copy(source.wstring(),L"\\\\.\\PhysicalDrive0",cancel,progress);check(!physicalTarget.success,"physical destination accepted");passed("physical disk destination rejected before any open");
 auto volumeTarget=copy(source.wstring(),L"\\\\.\\C:",cancel,progress);check(!volumeTarget.success,"volume destination accepted");passed("raw volume destination rejected before any open");
 check(!normalFilePath(fullPath((base/L"source.img:stream").wstring())),"alternate stream accepted");check(!normalFilePath(fullPath((base/L"NUL.img").wstring())),"reserved destination accepted");passed("alternate streams and reserved device filenames rejected");
 for(auto bad:{L"C:\\bad|parent\\image.img",L"C:\\bad<parent\\image.img",L"C:\\bad>parent\\image.img"})check(!normalFilePath(bad),"invalid destination parent accepted");passed("invalid characters in destination parent paths rejected");
 DWORD disk=999;check(physicalPath(L"\\\\.\\PhysicalDrive12",&disk)&&disk==12&&!physicalPath(L"\\\\.\\PhysicalDrive12\\")&&!physicalPath(L"\\\\.\\PhysicalDrive-1")&&!physicalPath(L"\\\\.\\C:"),"physical source parser accepts unintended devices");passed("physical source parser requires exact numbered disk path");
 {// .wimg capture through the reader thread
  const auto mixed=base/L"mixed.img";std::vector<BYTE> d(Chunk*6+512*5);for(size_t i=0;i<d.size();++i){const size_t c=i/Chunk;d[i]=c==1?0:c==3?BYTE((i*2654435761u)>>13):BYTE('a'+(i*7+c)%26);}writeBytes(mixed,d);
  auto capture=[&](const std::wstring&name,Hooks h,size_t threads=1){wimg::testThreads()=threads;auto r=copy(mixed.wstring(),(base/name).wstring(),cancel,progress,h);wimg::testThreads()=0;return r;};
  auto body=[&](const std::wstring&name){auto b=readBytes(base/name);check(b.size()>wimg::HeaderBytes,"image written");return std::vector<BYTE>(b.begin()+wimg::HeaderBytes,b.end());};
  auto sparse=[](uint64_t off,uint64_t){return off/Chunk==2||off/Chunk==4;};
  check(capture(L"ref.wimg",{}).success,"reference capture");Hooks hs;hs.unused=sparse;check(capture(L"ref-sparse.wimg",hs).success,"reference sparse capture");const auto ref=body(L"ref.wimg"),refSparse=body(L"ref-sparse.wimg");
  {Handle f(CreateFileW((base/L"ref-sparse.wimg").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));auto r=wimg::open(f.h);std::string m;for(auto&e:r->index)m+="ZSXLU"[e.method];check(m=="XZUXUXX","free chunks are Unused, the rest as before");}
  for(int k=0;k<20;++k){Hooks h;if(k%2)h.unused=sparse;h.read=[](HANDLE f,void*b,DWORD n,DWORD*got){Sleep(rand()%3);return ReadFile(f,b,n,got,nullptr);};h.write=[](HANDLE f,const void*b,DWORD n,DWORD*got){Sleep(rand()%3);return WriteFile(f,b,n,got,nullptr);};
   const auto name=L"timing"+std::to_wstring(k)+L".wimg";check(capture(name,h,k%4?8:1).success&&body(name)==(k%2?refSparse:ref),"the image bytes do not depend on read/write timing or the worker count");}
  passed(".wimg capture through the reader thread: same bytes under random delays, 1 or 8 workers, free chunks");
  for(bool free:{false,true}){Hooks h;h.compression=wimg::Low;if(free)h.unused=sparse;const auto name=std::wstring(L"low")+(free?L"-free":L"")+L".wimg";auto r=capture(name,h);check(r.success,"a Low capture verifies after capture with and without free-space skipping");
   Handle f(CreateFileW((base/name).c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));auto img=wimg::open(f.h);check(img&&img->header.version==wimg::Version,"a Low image is version 4");}
  passed("Low compression captures verify with and without free-space skipping");
  {Hooks h;h.skipBad=true;const ULONGLONG len=d.size();std::vector<ULONGLONG> bad{0,Chunk-512,Chunk,len-512};auto hit=[&](ULONGLONG from,ULONGLONG n){for(auto s:bad)if(s>=from&&s<from+n)return true;return false;};
   h.read=[&](HANDLE f,void*b,DWORD n,DWORD*got){LARGE_INTEGER z{},cur{};SetFilePointerEx(f,z,&cur,FILE_CURRENT);if(hit(ULONGLONG(cur.QuadPart),n)){SetLastError(ERROR_CRC);return FALSE;}return ReadFile(f,b,n,got,nullptr);};
   h.readAt=[&](HANDLE f,ULONGLONG off,void*b,DWORD n){if(hit(off,n)){SetLastError(ERROR_CRC);return false;}LARGE_INTEGER at{};at.QuadPart=LONGLONG(off);DWORD got=0;return SetFilePointerEx(f,at,nullptr,FILE_BEGIN)&&ReadFile(f,b,n,&got,nullptr)&&got==n;};
   auto r=capture(L"skipbad.wimg",h);const std::vector<std::pair<ULONGLONG,ULONGLONG>> want{{0,512},{Chunk-512,Chunk+512},{len-512,len}};check(r.success&&r.bad==want,"unreadable sectors at the start, across a chunk border and at the end are listed as before");
   Handle f(CreateFileW((base/L"skipbad.wimg").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));auto img=wimg::open(f.h);check(img&&(img->trailer.flags&wimg::UnreadableZeroed),"the image says it is not an exact copy");passed("skip unreadable sectors through the reader thread");}
  // Skipped sectors survive an interruption: 0 the journal lists them; 1 a journal from before 1.0 does not; 2 Skip is off on resume; 3 one more sector is lost.
  for(int scenario=0;scenario<4;++scenario){
   const auto name=L"skip-resume-"+std::to_wstring(scenario)+L".wimg";const auto dst=(base/name).wstring();
   std::vector<ULONGLONG> bad{512,Chunk+1024,Chunk*4ull+512};auto hit=[&](ULONGLONG from,ULONGLONG n){for(auto s:bad)if(s>=from&&s<from+n)return true;return false;};
   Hooks h;h.skipBad=true;h.resumable=true;h.sourceId=L"skip fixture";h.journalEvery=1;unsigned writes=0,limit=3; /* the header, chunk 0, chunk 2 (chunk 1 is all zero) */
   h.read=[&](HANDLE f,void*b,DWORD n,DWORD*got){LARGE_INTEGER z{},cur{};SetFilePointerEx(f,z,&cur,FILE_CURRENT);if(hit(ULONGLONG(cur.QuadPart),n)){SetLastError(ERROR_CRC);return FALSE;}return ReadFile(f,b,n,got,nullptr);};
   h.readAt=[&](HANDLE f,ULONGLONG off,void*b,DWORD n){if(hit(off,n)){SetLastError(ERROR_CRC);return false;}LARGE_INTEGER at{};at.QuadPart=LONGLONG(off);DWORD got=0;return SetFilePointerEx(f,at,nullptr,FILE_BEGIN)&&ReadFile(f,b,n,&got,nullptr)&&got==n;};
   h.write=[&](HANDLE f,const void*b,DWORD n,DWORD*got){if(++writes>limit){SetLastError(ERROR_DISK_FULL);return FALSE;}return WriteFile(f,b,n,got,nullptr);};
   auto first=capture(name,h);Journal j;const BootStores listed{{512,512},{Chunk+1024,512}};
   check(!first.success&&first.error==ERROR_DISK_FULL&&readJournal(journalPath(dst),j)&&j.chunks.size()>=2&&j.chunks.size()<4&&j.bad==listed,"the journal lists the sectors skipped in its chunks");
   h.resume=true;writes=0;
   if(scenario==1){std::istringstream in([&]{auto b=readBytes(journalPath(dst));return std::string(b.begin(),b.end());}());std::vector<BYTE> old;for(std::string line;std::getline(in,line);)if(line.rfind("bad ",0)){old.insert(old.end(),line.begin(),line.end());old.push_back('\n');}writeBytes(journalPath(dst),old);}
   if(scenario==2)h.skipBad=false;
   if(scenario==3)bad.push_back(4096);
   if(scenario>=2){auto kept=capture(name,h);
    check(!kept.success&&kept.error==ERROR_CRC&&fs::exists(resumePartial(dst))&&fs::exists(journalPath(dst))&&(scenario==3||kept.message.find(L"Tick Skip unreadable sectors")!=std::wstring::npos),"a resume that cannot vouch for the saved part keeps it and says why");continue;}
   if(scenario==0){bad.erase(bad.begin()); // this sector can be read again; the saved zeros are still a skipped sector
    limit=0;auto again=capture(name,h);Journal k;check(!again.success&&readJournal(journalPath(dst),k)&&k.chunks.size()==j.chunks.size()&&k.bad==listed,"a second interruption keeps the skipped sectors in the journal");}
   writes=0;limit=1000;auto done=capture(name,h);const std::vector<std::pair<ULONGLONG,ULONGLONG>> want{{512,1024},{Chunk+1024,Chunk+1536},{Chunk*4ull+512,Chunk*4ull+1024}};
   if(!done.success)std::wcerr<<done.message<<L"\n";
   check(done.success&&done.bad==want&&done.message.find(L"3 unreadable sectors")!=std::wstring::npos,"the resumed capture reports the sectors skipped before and after the interruption");
   Handle f(CreateFileW(dst.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr));auto img=wimg::open(f.h);auto expect=d;for(auto&r:want)std::fill(expect.begin()+size_t(r.first),expect.begin()+size_t(r.second),BYTE(0));std::vector<BYTE> back(d.size());
   check(img&&(img->trailer.flags&wimg::UnreadableZeroed)&&img->read(0,back.data(),back.size())==back.size()&&back==expect,"the resumed image is marked as not exact and holds the readable sectors");
  }
  {const auto file=(base/L"cut.journal").wstring();const std::string head="FIXMERE-RESUME 2\nlength "+std::to_string(d.size())+"\n",first="chunk "+std::to_string(wimg::HeaderBytes)+" 10 1 0\n",second="chunk "+std::to_string(wimg::HeaderBytes+10)+" 10 1 0\n";
   for(const auto& [text,chunks,bad]:{std::tuple<std::string,size_t,size_t>{"bad 512 512\n"+first,1,1},{first+"bad 512 512\n"+second,1,0},{first+"bad 4194304 51",1,0},{first+"bad 4194304 512",1,0},{first+"bad 4194304 18446744073709551104\n"+second,1,0}}){
    const auto all=head+text;writeBytes(file,std::vector<BYTE>(all.begin(),all.end()));Journal j;check(readJournal(file,j)&&j.chunks.size()==chunks&&j.bad.size()==bad,"a damaged or late line about skipped sectors ends the list before the chunk it belongs to");}}
  passed("resume keeps the sectors skipped before the interruption, with new and old journals");
  {Hooks h;h.resumable=true;h.sourceId=L"fixture";h.journalEvery=1;unsigned n=0;h.read=[&n](HANDLE f,void*b,DWORD k,DWORD*got){if(++n==4){SetLastError(ERROR_CRC);return FALSE;}return ReadFile(f,b,k,got,nullptr);};
   const auto dst=(base/L"resume.wimg").wstring();auto first=capture(L"resume.wimg",h);Journal j;
   check(!first.success&&first.error==ERROR_CRC&&fs::exists(resumePartial(dst))&&readJournal(journalPath(dst),j)&&!j.chunks.empty()&&j.chunks.size()<3,"a read failure while the reader is ahead keeps a partial whose journal lists only written chunks");
   const auto oldJournal=dst+L".waymark-journal",oldPartial=dst+L".waymark-partial";
   auto legacy=readBytes(journalPath(dst));
   const char previousMagic[]="WAYMARK-RESUME 2";
   std::copy_n(previousMagic,sizeof(previousMagic)-1,legacy.begin());
   writeBytes(oldJournal,legacy);
   fs::remove(dst+journalSuffix);fs::rename(dst+L".fixmere-partial",oldPartial);
   check(journalPath(dst)==oldJournal&&resumePartial(dst)==oldPartial,"the previous journal and partial are selected together");
   const auto oldSide=fs::path(journalPath(dst)+L".new");const std::vector<BYTE> savedSide{5,4,3,2,1};writeBytes(oldSide,savedSide);
   Hooks again;again.resumable=true;again.resume=true;again.sourceId=L"fixture";auto second=capture(L"resume.wimg",again);
   if(!second.success)std::wcerr<<second.message<<L" error "<<second.error<<L"\n";
   check(readBytes(oldSide)==savedSide,"resume must leave the legacy side file untouched");fs::remove(oldSide);
   check(second.success&&second.message.find(L"resumed")!=std::wstring::npos&&body(L"resume.wimg")==ref&&!fs::exists(oldJournal)&&!fs::exists(oldPartial),"the resumed capture equals an uninterrupted one");passed("failure mid-capture, then resume a previous-version journal");}
  {Hooks h;h.resumable=true;h.sourceId=L"fixture";h.journalEvery=1;unsigned n=0;h.read=[&](HANDLE f,void*b,DWORD k,DWORD*got){if(++n==3)cancel=true;return ReadFile(f,b,k,got,nullptr);};
   const auto dst=(base/L"cancel.wimg").wstring();auto r=capture(L"cancel.wimg",h);cancel=false;check(!r.success&&r.cancelled&&!fs::exists(dst)&&!fs::exists(resumePartial(dst))&&!fs::exists(journalPath(dst)),"a cancelled capture leaves no image, partial or journal");passed(".wimg cancel mid-capture");}
  {HANDLE gate=CreateEventW(nullptr,TRUE,FALSE,nullptr);Hooks h;unsigned n=0;h.read=[&n,gate](HANDLE f,void*b,DWORD k,DWORD*got){if(++n==2)WaitForSingleObject(gate,INFINITE);return ReadFile(f,b,k,got,nullptr);};
   auto job=std::async(std::launch::async,[&]{return capture(L"blocked.wimg",h);});Sleep(50);cancel=true;Sleep(50);check(job.wait_for(std::chrono::seconds(0))!=std::future_status::ready,"the capture waits for the blocked read");SetEvent(gate);
   auto r=job.get();cancel=false;CloseHandle(gate);check(!r.success&&r.cancelled&&!fs::exists(base/L"blocked.wimg"),"a read that blocks until released: cancel returns once it is released");noPartial(base);passed("cancel while a source read blocks");}
  for(int scenario=0;scenario<5;++scenario){
   const bool legacy=scenario==1,boundaryChanged=scenario==2,interruptInside=scenario==3;
   const std::wstring name=L"boot-resume-"+std::to_wstring(scenario)+L".wimg";
   const auto dst=(base/name).wstring();
   Hooks h;h.resumable=true;h.sourceId=L"boot fixture";h.journalEvery=1;
   if(!legacy)h.bootStores={{Chunk/2,Chunk*2}};
   unsigned sourceReads=0;
   h.read=[&](HANDLE f,void* b,DWORD n,DWORD* got){
    if(++sourceReads==(interruptInside?3u:5u)){SetLastError(ERROR_READ_FAULT);return FALSE;}
    return ReadFile(f,b,n,got,nullptr);
   };
   auto first=capture(name,h);Journal j;
   if(interruptInside){
    check(!first.success&&!fs::exists(journalPath(dst))&&!fs::exists(resumePartial(dst)),
          "a checkpoint cannot split the boot store across capture attempts");
    continue;
   }
   check(!first.success&&readJournal(journalPath(dst),j)&&j.bootStores==h.bootStores&&j.chunks.size()>=3&&j.chunks.size()<=4,
         "the journal round-trips boot store ranges after the write passes them");
   auto edited=d;
   edited[boundaryChanged?Chunk/2:Chunk]^=1;
   writeBytes(mixed,edited);
   Hooks again;again.resumable=true;again.resume=true;again.sourceId=h.sourceId;again.bootStores={{Chunk/2,Chunk*2}};
   if(scenario==4)again.bootStores.front().first+=512;
   auto second=capture(name,again);
   writeBytes(mixed,d);
   if(scenario==4){
    check(second.error==ERROR_INVALID_DATA&&second.partial==resumePartial(dst)&&
          fs::exists(second.partial)&&fs::exists(journalPath(dst)),
          "a different live EFI range preserves the prior capture and its snapshot cleanup signal");
    continue;
   }
   if(legacy||boundaryChanged)check(second.error==ResumeChanged,"legacy and boundary chunks must still compare");
   else check(second.success&&body(name)==ref&&verifyImage(dst,L"",cancel,progress).success,
              "resume keeps the original boot-store chunks, hashes them, and verifies the finished image");
  }
  passed("boot store resume preserves verified data and checks legacy and boundary chunks");
  {Hooks h;h.verify=false;check(capture(L"long.wimg",h).success,"capture for the verify cancel");Progress p;std::atomic<bool> stop{false};
   std::thread watch([&]{while(!p.done&&!stop)SwitchToThread();cancel=true;});auto r=verifyImage((base/L"long.wimg").wstring(),L"",cancel,p);stop=true;watch.join();cancel=false;
   check(!r.success&&r.cancelled,"verify cancelled from a second thread once it has started");passed("cancel mid-verify");}
  {// Uncached read-back
   const auto drive=L"read from the drive",cached=L"through Windows' file cache";auto r=capture(L"direct.wimg",{});check(r.success&&r.message.find(drive)!=std::wstring::npos,"verify after capture reads the image from the drive");
   for(int seam=0;seam<2;++seam){Hooks h;if(seam)h.reopen=[](HANDLE){return INVALID_HANDLE_VALUE;};else h.reopen=[](HANDLE f){return ReOpenFile(f,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,FILE_FLAG_NO_BUFFERING);}; // refused open; open whose reads are refused
    auto f=capture(L"fallback"+std::to_wstring(seam)+L".wimg",h);check(f.success&&f.message.find(cached)!=std::wstring::npos&&body(L"fallback"+std::to_wstring(seam)+L".wimg")==ref,"a destination that refuses direct reads falls back to the cache and says so");}
   Hooks raw;raw.reopen=[](HANDLE){return INVALID_HANDLE_VALUE;};auto rf=copy(mixed.wstring(),(base/L"fallback.img").wstring(),cancel,progress,raw);check(rf.success&&rf.message.find(cached)!=std::wstring::npos,"raw read-back falls back too");
   auto rd=copy(mixed.wstring(),(base/L"direct.img").wstring(),cancel,progress);check(rd.success&&rd.message.find(drive)!=std::wstring::npos&&rd.sha256==rf.sha256,"raw read-back from the drive");
   Hooks share;share.beforeVerify=[&](HANDLE h){std::wstring p(32768,L'\0');p.resize(GetFinalPathNameByHandleW(h,p.data(),32767,0));check(!p.empty(),"partial path");
    Handle writer(CreateFileW(p.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr));check(!writer.valid(),"nobody can open the partial for writing during verify");
    check(!MoveFileW(p.c_str(),(base/L"moved.partial").c_str()),"nobody can move the partial during verify");
    Handle reader(CreateFileW(p.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr));check(reader.valid(),"a reader sharing everything can open the partial");};
   check(capture(L"shared.wimg",share).success,"capture with the sharing checks");
   const auto odd=base/L"odd.bin";std::vector<BYTE> o(Chunk*2+4093);for(size_t i=0;i<o.size();++i)o[i]=BYTE(i*13+i/4096);writeBytes(odd,o);
   Handle u(CreateFileW(odd.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_NO_BUFFERING,nullptr));check(u.valid(),"uncached open");auto rdr=directReader(u.h);
   uint32_t s=3;auto rnd=[&]{s^=s<<13;s^=s>>17;s^=s<<5;return s;};std::vector<BYTE> got(Chunk+9000);
   for(int k=0;k<300;++k){const size_t off=rnd()%(o.size()+10),n=k%10==0?0:rnd()%(got.size());const bool fits=n==0||off+n<=o.size();
    check(rdr(off,got.data(),n)==fits&&(!fits||!memcmp(got.data(),o.data()+off,n)),"directReader equals the file for any offset and length; reads past the end fail");}
   std::atomic<bool> bad{false};std::vector<std::thread> many;for(unsigned t=0;t<8;++t)many.emplace_back([&,t]{std::vector<BYTE> b(70000);for(size_t off=t*511;off+b.size()<=o.size();off+=b.size()*3+t)if(!rdr(off,b.data(),b.size())||memcmp(b.data(),o.data()+off,b.size()))bad=true;});for(auto&t:many)t.join();check(!bad,"directReader from 8 threads at once");
   auto vw=verifyImage((base/L"direct.wimg").wstring(),L"",cancel,progress);check(vw.success&&vw.message.find(drive)!=std::wstring::npos,"standalone verify of a .wimg reads from the drive");
   auto vo=verifyImage(odd.wstring(),L"",cancel,progress);Sha256 h;h.add(o.data(),DWORD(o.size()));check(vo.success&&vo.bytes==o.size()&&vo.sha256==hex(h.finish()),"standalone verify of a raw file of odd length");
   auto ve=verifyImage((base/L"empty.img").wstring(),L"",cancel,progress);check(ve.success&&ve.sha256==L"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","standalone verify of an empty file");
   passed("uncached read-back: from the drive when allowed, cache fallback, sharing of the partial, directReader");}}

 {const auto image=(base/L"ref.wimg").wstring(),left=(base/L"ref.vhd.partial").wstring();writeBytes(left,{1,2,3});auto r=exportVhd(image,cancel,progress);
  check(!r.success&&r.error==ERROR_FILE_EXISTS&&r.message.find(L"ref.vhd.partial")!=std::wstring::npos&&readBytes(left)==std::vector<BYTE>({1,2,3}),"an unfinished VHD export is named, not overwritten");passed("leftover VHD partial is named");}
 const auto rawWithSector=(base/L"capture-geometry.img").wstring();
 check(writeSidecar(rawWithSector,abcResult.sha256,4096),"write captured logical sector metadata");
 const auto geometry=readRawReference(rawWithSector);
 check(geometry.sha==abcResult.sha256&&geometry.sector==4096,"read sector size from the same file as the reference digest");
 check(readRawReference((base/L"direct.img").wstring()).sector==0,"a legacy sidecar does not attest a logical sector size");
 auto fingerprint=verifyImage(abc.wstring(),L"",cancel,progress);check(fingerprint.success&&fingerprint.sha256==abcResult.sha256,"read-only image fingerprint failed");passed("existing image read-only SHA-256 fingerprint");
 auto match=verifyImage(abc.wstring(),abcResult.sha256,cancel,progress);check(match.success,"reference hash rejected");passed("image reference SHA-256 comparison");
 auto mismatch=verifyImage(abc.wstring(),std::wstring(64,L'0'),cancel,progress);check(!mismatch.success&&mismatch.error==ERROR_CRC,"bad image reference accepted");passed("reference mismatch reported without changing image");
 auto invalidHash=verifyImage(abc.wstring(),L"abc",cancel,progress);check(!invalidHash.success,"short reference accepted");passed("malformed image reference rejected");
{const auto damaged=base/L"damaged.wimg";HANDLE f=CreateFileW(damaged.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);std::vector<BYTE> junk(8192,0x5A);DWORD put=0;WriteFile(f,junk.data(),DWORD(junk.size()),&put,nullptr);CloseHandle(f);
 auto dv=verifyImage(damaged.wstring(),L"",cancel,progress);check(!dv.success&&dv.error==ERROR_CRC&&dv.message.find(L"header")!=std::wstring::npos,"a .wimg whose header does not open is not hashed as a raw file");passed("damaged .wimg header fails verification");}
 cancel=true;auto cancelledHash=verifyImage(abc.wstring(),L"",cancel,progress);check(!cancelledHash.success&&cancelledHash.cancelled,"hash cancellation ignored");cancel=false;passed("read-only hash cancellation");
 check(readBytes(source)==bytes,"source modified during tests");noPartial(base);passed("source remained unchanged across every error/fault case");
 std::cout<<"RESULT PASS "<<cases<<" cases; fixture directory: "<<base.u8string()<<'\n';return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
