#include "fixmere.hpp"
#include "system_overview.hpp"
#include "tools.hpp"
#include "shell_integration.hpp"
#include "recycle.hpp"
#include <initializer_list>

static HANDLE report=INVALID_HANDLE_VALUE;
static unsigned passed=0,failed=0,skipped=0;
static void Report(const char* text) {
    DWORD length=0; while (text[length]) ++length;
    DWORD wrote=0; if (report!=INVALID_HANDLE_VALUE) WriteFile(report,text,length,&wrote,nullptr);
}
void ReportSelfTestDetail(const wchar_t* text){char bytes[4096];int count=WideCharToMultiByte(CP_UTF8,0,text,-1,bytes,4096,nullptr,nullptr);if(count)Report(bytes);}
static void Check(bool value,const char* name) {
    Report(value ? "PASS  " : "FAIL  "); Report(name); Report("\r\n");
    if (value) ++passed; else ++failed;
}
static void Skip(const char* name) { ++skipped; Report("SKIP  "); Report(name); Report("\r\n"); }
static bool Fixture(const wchar_t* path,BYTE seed,unsigned length=200003) {
    HANDLE h=CreateFileW(path,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    BYTE block[1024]; for (unsigned i=0;i<1024;++i) block[i]=static_cast<BYTE>((i*17+seed)%256);
    unsigned left=length; bool good=true;
    while (left) { DWORD count=left>1024 ? 1024 : left,wrote=0; if (!WriteFile(h,block,count,&wrote,nullptr) || wrote!=count) { good=false; break; } left-=count; }
    good=FlushFileBuffers(h)!=FALSE && good; CloseHandle(h); return good;
}
static bool Exists(const wchar_t* path) { return GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES; }
static bool NoPartials(const wchar_t* directory) {
    wchar_t* pattern=Join(directory,L".fixmere-*.partial"); if (!pattern) return false;
    WIN32_FIND_DATAW data={}; HANDLE h=FindFirstFileW(pattern,&data); Release(pattern);
    if (h!=INVALID_HANDLE_VALUE) { FindClose(h); return false; }
    return GetLastError()==ERROR_FILE_NOT_FOUND;
}
static bool SameData(const wchar_t* a,const wchar_t* b) { Job* j=NewJob(); if (!j) return false; bool ok=CompareFiles(j,a,b); FreeJob(j); return ok; }
static bool TestReviewedRename(const wchar_t* root){
    auto original=Join(root,L"rename-original.bin"),retained=Join(root,L"rename-retained.bin"),renamed=Join(root,L"rename-result.bin");
    ReviewedRename target={};bool ok=original && retained && renamed && Fixture(original,22,31) && PrepareReviewedRename(original,target);
    if(ok){ok=MoveFileW(original,retained) && Fixture(original,23,32) && !ApplyReviewedRename(target,L"rename-result.bin") && Exists(original) && !Exists(renamed);}
    FreeReviewedRename(target);
    if(ok){ok=PrepareReviewedRename(original,target) && ApplyReviewedRename(target,L"rename-result.bin") && Exists(renamed) && !Exists(original);}
    FreeReviewedRename(target);Release(original);Release(retained);Release(renamed);return ok;
}
static wchar_t* TestFolder(const wchar_t* root,const wchar_t* name) {
    wchar_t* p=Join(root,name); if (p && !CreateDirectoryW(p,nullptr)) { Release(p); return nullptr; } return p;
}
static ULONGLONG SizeOf(const wchar_t* path){WIN32_FILE_ATTRIBUTE_DATA d={};return GetFileAttributesExW(path,GetFileExInfoStandard,&d)?(static_cast<ULONGLONG>(d.nFileSizeHigh)<<32)|d.nFileSizeLow:~0ull;}
static bool TestMultiRename(const wchar_t* root){
    auto dir=TestFolder(root,L"multi-rename");if(!dir)return false;
    auto a=Join(dir,L"a.txt"),b=Join(dir,L"b.txt"),c=Join(dir,L"c.txt");
    bool ok=a && b && c && Fixture(a,1,10) && Fixture(b,2,20);
    const wchar_t* from[]={L"a.txt",L"b.txt"};const wchar_t* swapped[]={L"b.txt",L"a.txt"};const wchar_t* fresh[]={L"c.txt",L"d.txt"};
    ReviewedRename reviewed[2]{};ok=ok&&PrepareReviewedRename(a,reviewed[0])&&PrepareReviewedRename(b,reviewed[1]);
    ok=ok && RenameMany(dir,2,from,swapped,reviewed) && SizeOf(a)==20 && SizeOf(b)==10; // swapped names
    ok=ok && RenameMany(dir,2,swapped,from,reviewed) && SizeOf(a)==10 && SizeOf(b)==20; // undo
    HANDLE held=ok?CreateFileW(b,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr):INVALID_HANDLE_VALUE; // no delete sharing: b cannot be renamed
    ok=ok && held!=INVALID_HANDLE_VALUE && !RenameMany(dir,2,from,fresh,reviewed) && SizeOf(a)==10 && !Exists(c);
    if(held!=INVALID_HANDLE_VALUE)CloseHandle(held);
    auto leftovers=Join(dir,L".fixmere-rename-*");WIN32_FIND_DATAW data={};HANDLE find=leftovers?FindFirstFileW(leftovers,&data):INVALID_HANDLE_VALUE;
    ok=ok && leftovers && find==INVALID_HANDLE_VALUE;if(find!=INVALID_HANDLE_VALUE)FindClose(find);
    for(auto& item:reviewed)FreeReviewedRename(item);
    Release(leftovers);Release(a);Release(b);Release(c);Release(dir);return ok;
}
static bool TestParentPin(const wchar_t* root){
    auto parent=TestFolder(root,L"directory-pin"),moved=Join(root,L"directory-pin-relocated");HANDLE pin=INVALID_HANDLE_VALUE;
    auto canonical=parent?CanonicalDirectory(parent,&pin):nullptr;
    bool ok=canonical&&moved&&pin!=INVALID_HANDLE_VALUE&&!MoveFileW(parent,moved);
    if(pin!=INVALID_HANDLE_VALUE)CloseHandle(pin);
    ok=ok&&MoveFileW(parent,moved)&&Exists(moved)&&!Exists(parent);Release(canonical);Release(parent);Release(moved);return ok;
}
static bool TestLongKeepBoth(const wchar_t* root){
    wchar_t leaf[256];for(unsigned i=0;i<251;++i)leaf[i]=L'a';CopyText(leaf+251,5,L".bin");
    auto source=Join(root,L"long-name-source"),target=Join(root,L"long-name-target");
    bool ok=source&&target&&CreateDirectoryW(source,nullptr)&&CreateDirectoryW(target,nullptr);
    auto a=source?Join(source,leaf):nullptr,b=target?Join(target,leaf):nullptr;auto job=NewJob();
    ok=ok&&a&&b&&Fixture(a,27,51)&&Fixture(b,33,71)&&job;
    if(ok){job->conflictChoice=ConflictChoice::KeepBoth;ok=CopyNode(job,a,b)&&job->copied==1&&!job->errors&&Exists(a)&&Exists(b);}
    FreeJob(job);Release(a);Release(b);Release(source);Release(target);return ok;
}
static FILETIME YearTime(WORD year){SYSTEMTIME st={year,1,0,1,12,0,0,0};FILETIME ft={};SystemTimeToFileTime(&st,&ft);return ft;}
static void Stamp(const wchar_t* path,WORD year){FILETIME ft=YearTime(year);HANDLE h=CreateFileW(path,FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);if(h!=INVALID_HANDLE_VALUE){SetFileTime(h,&ft,&ft,&ft);CloseHandle(h);}}
static bool WrittenIn(const wchar_t* path,WORD year){WIN32_FILE_ATTRIBUTE_DATA d={};FILETIME ft=YearTime(year);return GetFileAttributesExW(path,GetFileExInfoStandard,&d)&&CompareFileTime(&d.ftLastWriteTime,&ft)==0;}
// Transfer policies: update-if-newer, rename-to-.old, category filter (moves keep unmatched files) and folder timestamps.
static bool TestTransferPolicies(const wchar_t* root){
    auto src=TestFolder(root,L"policy-source"),dst=TestFolder(root,L"policy-target");bool ok=src&&dst;
    auto a=src?Join(src,L"newer.bin"):nullptr,b=dst?Join(dst,L"newer.bin"):nullptr,c=src?Join(src,L"older.bin"):nullptr,d=dst?Join(dst,L"older.bin"):nullptr;
    ok=ok&&a&&b&&c&&d&&Fixture(a,1,100)&&Fixture(b,2,100)&&Fixture(c,3,100)&&Fixture(d,4,100);
    if(ok){Stamp(a,2020);Stamp(b,2010);Stamp(c,2010);Stamp(d,2020);}
    auto j=NewJob();if(j){j->conflictChoice=ConflictChoice::UpdateNewer;ok=ok&&CopyNode(j,a,b)&&CopyNode(j,c,d)&&j->copied==1&&j->skipped==1&&SameData(a,b)&&!SameData(c,d);}else ok=false;FreeJob(j);
    auto e=src?Join(src,L"kept.bin"):nullptr,f=dst?Join(dst,L"kept.bin"):nullptr,g=dst?Join(dst,L"kept.bin.old"):nullptr,ref=root?Join(root,L"kept-reference.bin"):nullptr;
    ok=ok&&e&&f&&g&&ref&&Fixture(e,5,100)&&Fixture(f,6,100)&&Fixture(ref,6,100);
    j=NewJob();if(j){j->conflictChoice=ConflictChoice::RenameOld;ok=ok&&CopyNode(j,e,f)&&SameData(e,f)&&SameData(g,ref);}else ok=false;FreeJob(j);
    auto tree=src?TestFolder(src,L"tree"):nullptr,doc=tree?Join(tree,L"report.PDF"):nullptr,app=tree?Join(tree,L"setup.exe"):nullptr;
    auto treeTarget=dst?Join(dst,L"tree"):nullptr,docTarget=treeTarget?Join(treeTarget,L"report.PDF"):nullptr,appTarget=treeTarget?Join(treeTarget,L"setup.exe"):nullptr;
    ok=ok&&doc&&app&&treeTarget&&Fixture(doc,7,100)&&Fixture(app,8,100);if(ok)Stamp(tree,2005);
    j=NewJob();if(j){j->moving=true;j->filter=L"*.pdf;*.doc?";ok=ok&&CopyNode(j,tree,treeTarget)&&j->filtered==1&&Exists(docTarget)&&!Exists(doc)&&!Exists(appTarget)&&Exists(app)&&Exists(tree)&&WrittenIn(treeTarget,2005);}else ok=false;FreeJob(j);
    wchar_t* all[]={a,b,c,d,e,f,g,ref,doc,app,docTarget,appTarget,treeTarget,tree,src,dst};for(auto p:all)Release(p);return ok;
}
// A copied or moved folder keeps Hidden and Read-only: Windows reads a folder's own icon only from a read-only or system folder.
static bool TestFolderAttributes(const wchar_t* root){
    const DWORD wanted=FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_READONLY;
    auto src=TestFolder(root,L"attributes-source"),dst=Join(root,L"attributes-target"),moved=Join(root,L"attributes-moved");
    auto file=src?Join(src,L"desktop.ini"):nullptr;
    bool ok=src&&dst&&moved&&file&&Fixture(file,9,40)&&SetFileAttributesW(src,wanted);
    auto j=NewJob();ok=ok&&j&&CopyNode(j,src,dst)&&(GetFileAttributesW(dst)&wanted)==wanted;FreeJob(j);
    if(ok)SetFileAttributesW(dst,FILE_ATTRIBUTE_NORMAL);
    j=NewJob();ok=ok&&j&&CopyNode(j,src,dst)&&!(GetFileAttributesW(dst)&wanted);FreeJob(j); // an existing folder keeps its own
    j=NewJob();if(j)j->moving=true;ok=ok&&j&&CopyNode(j,src,moved)&&(GetFileAttributesW(moved)&wanted)==wanted&&!Exists(src);FreeJob(j);
    Release(file);Release(src);Release(dst);Release(moved);return ok;
}
static bool TestMoveRecovery(const wchar_t* root){
    auto a=Join(root,L"retry-move-source.bin"),b=Join(root,L"retry-move-target.bin");auto original=NewJob();
    HANDLE lock=a&&Fixture(a,68,89)?CreateFileW(a,GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr):INVALID_HANDLE_VALUE;
    bool ok=a&&b&&original&&lock!=INVALID_HANDLE_VALUE;
    if(ok){original->moving=true;ok=!CopyNode(original,a,b)&&original->failures&&original->failures->fromMove;}
    if(lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);
    auto retry=ok?PrepareFailureRetry(original->failures,false):nullptr;
    if(retry){retry->preflight=false;retry->askOnConflict=false;RunJob(retry);ok=retry->recoveryCopy&&retry->verify&&!retry->moving&&retry->copied==1&&retry->moved==0&&Exists(a)&&SameData(a,b);}else ok=false;
    FreeJob(retry);FreeJob(original);Release(a);Release(b);return ok;
}
static bool TestRetryQueue(const wchar_t* root) {
    auto directory=TestFolder(root,L"retry-tree"),destination=Join(root,L"retry-tree-copy");
    auto good=directory ? Join(directory,L"good.bin") : nullptr,bad=directory ? Join(directory,L"locked.bin") : nullptr;
    auto goodTarget=destination ? Join(destination,L"good.bin") : nullptr,badTarget=destination ? Join(destination,L"locked.bin") : nullptr;
    bool ok=directory && destination && good && bad && goodTarget && badTarget && Fixture(good,17,41) && Fixture(bad,31,83);
    HANDLE locked=ok ? CreateFileW(bad,GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr) : INVALID_HANDLE_VALUE;
    auto job=NewJob(); ok=ok && locked!=INVALID_HANDLE_VALUE && job;
    if (ok) {
        bool copied=CopyNode(job,directory,destination);
        ok=!copied && job->copied==1 && job->errors==1 && CountFailures(job->failures)==1 &&
            Equal(job->failures->source,bad) && Equal(job->failures->destination,badTarget) && SameData(good,goodTarget);
        CopyNode(job,bad,badTarget);
        ok=ok && job->errors==2 && CountFailures(job->failures)==1;
    }
    if (locked!=INVALID_HANDLE_VALUE) CloseHandle(locked);
    auto retry=NewJob();
    if (ok && retry) {
        retry->isRetry=true;
        ok=AddTask(retry,job->failures->source,job->failures->destination);
        if (ok) {
            auto skipped=PrepareFailureRetry(job->failures,true);
            ok=skipped && Fixture(badTarget,19,53);
            if (ok) {
                skipped->preflight=false; skipped->askOnConflict=false;
                RunJob(skipped);
                ok=skipped->first->attempted && !skipped->first->recovered && skipped->skipped==1 && skipped->copied==0;
            }
            FreeJob(skipped);
            ok=ok && DeleteFileW(badTarget);
        }
        if (ok) { RunJob(retry); ok=retry->first->recovered && retry->copied==1 && retry->completedBytes==83 && !retry->errors && SameData(bad,badTarget) && SameData(good,goodTarget); }
    } else ok=false;
    auto canceled=NewJob();
    if (ok && canceled && AddTask(canceled,bad,badTarget)) {
        InterlockedExchange(&canceled->canceled,1); RunJob(canceled);
        ok=!canceled->first->attempted && !canceled->first->recovered && !canceled->copied;
    } else ok=false;
    FreeJob(canceled); FreeJob(retry); FreeJob(job);
    Release(directory); Release(destination); Release(good); Release(bad); Release(goodTarget); Release(badTarget); return ok;
}
static bool TestFileCommands(const wchar_t* root) {
    auto source=TestFolder(root,L"command-source"),target=TestFolder(root,L"command-target");
    auto file=source ? Join(source,L"dropped.txt") : nullptr,copy=target ? Join(target,L"dropped.txt") : nullptr;
    auto sub=target ? TestFolder(target,L"folder-under-pointer") : nullptr;
    bool ok=source && target && file && copy && sub && Fixture(file,44,137);
    wchar_t* paths[]={file}; ShellPaths files={1,paths};
    auto j=ok ? PrepareFileJob(files,target,false,true,0) : nullptr;
    if (j) { j->preflight=false; RunJob(j); ok=j->copied==1 && !j->errors && Exists(file) && SameData(file,copy); }
    else ok=false;
    FreeJob(j);
    auto bad=source ? PrepareFileJob(files,source,false,true,0) : nullptr;
    ok=ok && !bad; FreeJob(bad);
    // Skip conflicts must never remove a cut source.
    j=ok ? PrepareFileJob(files,target,true,false,2) : nullptr;
    if (j) { j->preflight=false; RunJob(j); ok=j->verify && j->skipped==1 && j->moved==0 && Exists(file); }
    else ok=false;
    FreeJob(j);
    auto both=source ? Join(source,L"both.bin") : nullptr,bothTarget=target ? Join(target,L"both.bin") : nullptr;
    auto numbered=target ? Join(target,L"both (1).bin") : nullptr,expected=root ? Join(root,L"move-expected.bin") : nullptr,oldExpected=root ? Join(root,L"move-old-target.bin") : nullptr;
    bool bothFixtures=both && bothTarget && numbered && expected && oldExpected && Fixture(both,19,411) && Fixture(bothTarget,66,411) && Fixture(expected,19,411) && Fixture(oldExpected,66,411);
    wchar_t* bothPaths[]={both}; ShellPaths bothFiles={1,bothPaths};
    j=bothFixtures ? PrepareFileJob(bothFiles,target,true,false,3) : nullptr;
    if (j) { j->preflight=false; RunJob(j); ok=ok && j->copied==1 && j->moved==1 && !j->errors && !Exists(both) && SameData(numbered,expected) && SameData(bothTarget,oldExpected); }
    else ok=false;
    FreeJob(j); Release(both); Release(bothTarget); Release(numbered); Release(expected); Release(oldExpected);
    // A second handle that allows reading but denies DELETE must leave the
    // source in place even after the destination is verified and committed.
    auto locked=source ? Join(source,L"locked-source.bin") : nullptr,lockedTarget=target ? Join(target,L"locked-source.bin") : nullptr;
    HANDLE lock=locked && Fixture(locked,81,291) ? CreateFileW(locked,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr) : INVALID_HANDLE_VALUE;
    j=NewJob(); if (j) j->moving=true;
    bool moved=j && lock!=INVALID_HANDLE_VALUE && CopyNode(j,locked,lockedTarget);
    ok=ok && !moved && j && j->copied==1 && !j->moved && j->errors && Exists(locked) && SameData(locked,lockedTarget);
    if (lock!=INVALID_HANDLE_VALUE) CloseHandle(lock);
    FreeJob(j);
    // Repeat as an ordinary copy after releasing the lock, then perform a real move.
    j=ok ? PrepareFileJob(files,target,true,false,1) : nullptr;
    if (j) { j->preflight=false; RunJob(j); ok=j->copied==1 && j->moved==1 && !j->errors && !Exists(file) && Exists(copy); }
    else ok=false;
    FreeJob(j);
    auto tree=source ? TestFolder(source,L"move-tree") : nullptr,treeTarget=target ? Join(target,L"move-tree") : nullptr;
    auto child=tree ? Join(tree,L"child.bin") : nullptr;
    j=NewJob(); if (j) j->moving=true;
    ok=ok && tree && treeTarget && child && Fixture(child,77,333) && j && CopyNode(j,tree,treeTarget) && !Exists(tree) && j->moved==1;
    // Same-volume moves rename instead of copying bytes.
    auto movedChild=treeTarget ? Join(treeTarget,L"child.bin") : nullptr;HANDLE renamed=movedChild ? CreateFileW(movedChild,FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr) : INVALID_HANDLE_VALUE;
    ok=ok && renamed!=INVALID_HANDLE_VALUE && j->completedBytes==333 && j->currentSize==0; /* currentSize stays 0: no byte copy ran. */if (renamed!=INVALID_HANDLE_VALUE) CloseHandle(renamed);Release(movedChild);
    FreeJob(j);
    auto cancel=source ? Join(source,L"cancel-move.bin") : nullptr,cancelTarget=target ? Join(target,L"cancel-move.bin") : nullptr;
    j=NewJob(); if (j) { j->moving=true; j->testCancelOnProgress=true; }
    bool cancelFixture=cancel && Fixture(cancel,16,BUFFER_SIZE*8);
    moved=j && cancelFixture && CopyNode(j,cancel,cancelTarget);
    ok=ok && !moved && Exists(cancel) && !Exists(cancelTarget) && j && !j->moved;
    FreeJob(j);
    Release(cancel); Release(cancelTarget); Release(source); Release(target); Release(file); Release(copy); Release(sub); Release(locked); Release(lockedTarget); Release(tree); Release(treeTarget); Release(child);
    return ok;
}
// Many chosen items: one inside another and equal targets are refused in either order; names that only begin the same are fine.
static bool TestSelectionRefusals(const wchar_t* root){
    auto src=TestFolder(root,L"choice"),dst=TestFolder(root,L"choice-target"),folder=src?TestFolder(src,L"ab"):nullptr,other=src?TestFolder(src,L"a"):nullptr;
    auto inside=folder?Join(folder,L"one.txt"):nullptr,same=other?Join(other,L"ONE.TXT"):nullptr,sibling=src?Join(src,L"ab c.txt"):nullptr,dash=src?Join(src,L"ab-c.txt"):nullptr,upper=src?Join(src,L"AB"):nullptr;
    bool ok=src&&dst&&inside&&same&&sibling&&dash&&upper&&Fixture(inside,1,10)&&Fixture(same,2,10)&&Fixture(sibling,3,10)&&Fixture(dash,4,10);
    auto accepted=[&](std::initializer_list<wchar_t*> items){
        ShellPaths files={static_cast<unsigned>(items.size()),const_cast<wchar_t**>(items.begin())};auto j=PrepareFileJob(files,dst,false,true,0);
        const bool made=j!=nullptr;if(!made)ok=ok&&GetLastError()==ERROR_INVALID_PARAMETER;FreeJob(j);return made;};
    ok=ok&&accepted({folder,other,sibling,dash})&&accepted({dash,sibling,other,folder})&&accepted({inside,sibling});
    ok=ok&&!accepted({folder,sibling,inside})&&!accepted({inside,dash,folder})&&!accepted({folder,upper})&&!accepted({inside,same});
    wchar_t* all[]={inside,same,sibling,dash,upper,folder,other,src,dst};for(auto p:all)Release(p);return ok;
}
// The scan before a copy uses what the folder listing told it, and asks nothing about a target folder that does not exist yet.
static bool TestScanQueries(const wchar_t* root){
    auto src=TestFolder(root,L"scan"),sub=src?TestFolder(src,L"sub"):nullptr,dst=Join(root,L"scan-target");bool ok=src&&sub&&dst;
    for(unsigned i=0;ok&&i<40;++i){wchar_t name[32];wsprintfW(name,L"%u.bin",i);auto file=Join(i%2?sub:src,name);ok=file&&Fixture(file,static_cast<BYTE>(i),100+i);Release(file);}
    auto j=NewJob();ok=ok&&j&&AddTask(j,src,dst)&&ScanJob(j)&&j->scanQueries==2&&j->plannedFiles==40&&j->plannedDirectories==2&&j->plannedBytes==4780&&!j->collisions&&!j->scanErrors;
    auto there=ok&&CreateDirectoryW(dst,nullptr)?Join(dst,L"2.bin"):nullptr;ok=ok&&there&&Fixture(there,1,5)&&ScanJob(j)&&j->collisions==1&&j->plannedFiles==40&&j->plannedBytes==4780;
    FreeJob(j);Release(there);Release(src);Release(sub);Release(dst);return ok;
}
static bool NoStreams(const wchar_t*){return false;}
static bool AddStream(const wchar_t* path,const wchar_t* stream){
    wchar_t name[PATH_LIMIT];CopyText(name,PATH_LIMIT,path);lstrcatW(name,stream);return Fixture(name,12,40);
}
// A FAT32 or exFAT target: only a lost "downloaded" mark is accepted. A move with any other extra data keeps the original.
static bool TestStreamlessTarget(const wchar_t* root){
    auto src=TestFolder(root,L"streamless"),dst=TestFolder(root,L"streamless-target");
    auto a=src?Join(src,L"download.bin"):nullptr,b=dst?Join(dst,L"download.bin"):nullptr,c=src?Join(src,L"notes.bin"):nullptr,d=dst?Join(dst,L"notes.bin"):nullptr;
    auto before=Join(root,L"streamless-a.bin"),old=Join(root,L"streamless-old.bin");
    bool ok=a&&b&&c&&d&&before&&old&&Fixture(a,31,5000)&&Fixture(before,31,5000)&&Fixture(c,32,5000)&&Fixture(old,99,70)&&Fixture(b,99,70)&&Fixture(d,99,70)&&
        AddStream(a,L":Zone.Identifier")&&AddStream(c,L":Zone.Identifier")&&AddStream(c,L":notes");
    const auto real=TargetKeepsStreams;TargetKeepsStreams=NoStreams;
    // The targets exist, so the move copies, checks and deletes instead of renaming on this volume.
    auto move=[&](const wchar_t* from,const wchar_t* to){auto j=NewJob();if(j){j->moving=j->verify=j->replace=true;CopyNode(j,from,to);}return j;};
    auto j=ok?move(a,b):nullptr;ok=ok&&j&&j->moved==1&&!j->errors&&j->zoneLost==1&&!Exists(a)&&SameData(before,b);FreeJob(j);
    j=ok?move(c,d):nullptr;ok=ok&&j&&!j->moved&&!j->copied&&j->errors==1&&j->lastFailure==ERROR_STREAMS_NOT_KEPT&&!j->zoneLost&&Exists(c)&&SameData(old,d)&&NoPartials(dst);FreeJob(j);
    // A copy keeps its original, so the same file is copied and the loss is counted: alone, and by the small-file workers.
    auto single=ok?Join(root,L"streamless-single.bin"):nullptr,folder=ok?Join(root,L"streamless-folder"):nullptr;
    for(auto target:{single,folder}){j=NewJob();ok=ok&&target&&j&&CopyNode(j,target==single?c:src,target)&&j->copied==1&&j->extraDataLost==1&&j->zoneLost==1&&!j->errors;FreeJob(j);}
    ok=ok&&SameData(c,single);Release(single);Release(folder);
    auto tree=ok?Join(root,L"streamless-tree"):nullptr;ok=ok&&tree&&DeleteFileW(c)&&Fixture(a,31,5000)&&AddStream(a,L":Zone.Identifier"); // the small-file workers
    j=NewJob();ok=ok&&j&&CopyNode(j,src,tree)&&j->copied==1&&j->zoneLost==1&&!j->errors;FreeJob(j);TargetKeepsStreams=real;
    wchar_t text[200];ErrorText(ERROR_STREAMS_NOT_KEPT,text,200);ok=ok&&wcsstr(text,L"original was kept");
    wchar_t* all[]={a,b,c,d,before,old,tree,src,dst};for(auto p:all)Release(p);return ok;
}
// A move to another drive reads the copy back once and holds it until the original is deleted. Where it cannot be held, it is read again.
static DWORD lateWrite=0;
static void WriteLate(const wchar_t* path){
    HANDLE h=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    lateWrite=h==INVALID_HANDLE_VALUE?GetLastError():0;if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);
}
static void SwapLate(const wchar_t* path){if(DeleteFileW(path))Fixture(path,45,5000);}
static bool TestMoveCheckedOnce(const wchar_t* root){
    auto src=TestFolder(root,L"checked-once"),dst=TestFolder(root,L"checked-once-target");
    auto a=src?Join(src,L"a.bin"):nullptr,b=dst?Join(dst,L"a.bin"):nullptr,before=Join(root,L"checked-once.bin");
    bool ok=a&&b&&before&&Fixture(a,44,5000)&&Fixture(before,44,5000)&&Fixture(b,9,70);
    // The target exists, so the move copies instead of renaming on this volume.
    auto move=[&](void (*late)(const wchar_t*)){AfterCommit=late;auto j=NewJob();if(j){j->moving=j->verify=j->replace=true;CopyNode(j,a,b);}AfterCommit=nullptr;return j;};
    auto j=ok?move(WriteLate):nullptr;ok=ok&&j&&j->moved==1&&!j->errors&&j->comparedBytes==5000&&lateWrite==ERROR_SHARING_VIOLATION&&!Exists(a)&&SameData(before,b);FreeJob(j);
    ok=ok&&Fixture(a,44,5000);j=ok?move(SwapLate):nullptr;ok=ok&&j&&j->moved==1&&!j->errors&&j->comparedBytes==5000&&SameData(before,b);FreeJob(j);
    HoldCheckedCopy=false;ok=ok&&Fixture(a,44,5000);j=ok?move(nullptr):nullptr;ok=ok&&j&&j->moved==1&&j->comparedBytes==10000&&SameData(before,b);FreeJob(j);
    ok=ok&&Fixture(a,44,5000);j=ok?move(SwapLate):nullptr;HoldCheckedCopy=true;ok=ok&&j&&!j->moved&&j->errors==1&&Exists(a)&&SameData(before,a);FreeJob(j);
    wchar_t* all[]={a,b,before,src,dst};for(auto p:all)Release(p);return ok;
}
// How copies are confirmed on the drive. The drive is played by a hook, so this needs no administrator rights.
static unsigned asked=0,confirmed=0;static bool driveTakes=true,driveSaves=true;static Job* watched=nullptr;static LONG confirmedAtCommit=0;
static bool PlayDrive(const wchar_t*,bool ask){if(ask){++asked;return driveTakes;}++confirmed;if(!driveSaves)SetLastError(ERROR_IO_DEVICE);return driveSaves;}
static void NoteCommit(const wchar_t*){confirmedAtCommit=watched->fileConfirmations;}
static void CancelAtCommit(const wchar_t*){InterlockedExchange(&watched->canceled,1);}
static bool LogHas(const wchar_t* path,const char* text){
    char data[8192]={};DWORD got=0;HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(h!=INVALID_HANDLE_VALUE){ReadFile(h,data,8191,&got,nullptr);CloseHandle(h);}return strstr(data,text)!=nullptr;
}
static bool TestConfirmation(const wchar_t* root){
    auto src=TestFolder(root,L"confirm"),sub=src?TestFolder(src,L"sub"):nullptr,a=src?Join(src,L"a.bin"):nullptr,b=sub?Join(sub,L"b.bin"):nullptr,big=Join(root,L"confirm-big.bin"),log=Join(root,L"confirm.tsv");
    bool ok=a&&b&&big&&log&&Fixture(a,1,5000)&&Fixture(b,2,6000)&&Fixture(big,3,8*BUFFER_SIZE);
    const auto real=ConfirmVolume;ConfirmVolume=PlayDrive;
    auto run=[&](const wchar_t* from,const wchar_t* name,ConflictChoice choice,bool moving,ULONGLONG planned){
        asked=confirmed=0;auto to=Join(root,name);auto j=NewJob();
        if(j&&to&&AddTask(j,from,to)){watched=j;j->plannedFiles=planned;j->moving=moving;j->conflictChoice=choice;j->replace=choice==ConflictChoice::OverwriteAll;j->log=CreateFileW(log,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,0,nullptr);RunJob(j);CloseHandle(j->log);j->log=INVALID_HANDLE_VALUE;}
        else ok=false;
        Release(to);return j;};
    auto j=run(src,L"confirm-1",ConflictChoice::SkipAll,false,300);ok=ok&&j->copied==2&&!j->errors&&!j->fileConfirmations&&asked==1&&confirmed==1&&LogHas(log,"CONFIRMED_ON_DRIVE")&&LogHas(log,"JOB_FINISHED\t");FreeJob(j);
    driveSaves=false;j=run(src,L"confirm-2",ConflictChoice::SkipAll,false,300);ok=ok&&j->copied==2&&j->errors==1&&j->notConfirmed&&j->lastFailure==ERROR_IO_DEVICE&&!j->first->recovered&&LogHas(log,"NOT_CONFIRMED_ON_DRIVE")&&LogHas(log,"JOB_FINISHED_NOT_CONFIRMED")&&!LogHas(log,"JOB_FINISHED\t");FreeJob(j);driveSaves=true;
    driveTakes=false;j=run(src,L"confirm-3",ConflictChoice::SkipAll,false,300);ok=ok&&j->copied==2&&j->fileConfirmations==2&&!confirmed&&!j->errors;FreeJob(j);driveTakes=true; // a network folder
    j=run(src,L"confirm-4",ConflictChoice::SkipAll,false,5);ok=ok&&j->copied==2&&j->fileConfirmations==2&&!asked&&!confirmed;FreeJob(j); // a few files
    j=run(src,L"confirm-1",ConflictChoice::OverwriteAll,false,300);ok=ok&&j->copied==2&&j->fileConfirmations==2&&!confirmed;FreeJob(j);
    j=run(src,L"confirm-1",ConflictChoice::RenameOld,false,300);ok=ok&&j->copied==2&&j->fileConfirmations==2&&!confirmed;FreeJob(j);
    AfterCommit=CancelAtCommit;j=run(big,L"confirm-5.bin",ConflictChoice::SkipAll,false,300);AfterCommit=nullptr;ok=ok&&j->canceled&&j->copied==1&&confirmed==1&&LogHas(log,"CONFIRMED_ON_DRIVE");FreeJob(j);
    confirmedAtCommit=0;AfterCommit=NoteCommit;j=run(a,L"confirm-3\\a.bin",ConflictChoice::OverwriteAll,true,300);AfterCommit=nullptr;ok=ok&&j->moved==1&&confirmedAtCommit==1&&!asked&&!confirmed&&!Exists(a);FreeJob(j);
    ConfirmVolume=real;wchar_t* all[]={src,sub,a,b,big,log};for(auto p:all)Release(p);return ok;
}
// Files of many small folders are copied together; every folder still gets its own times and attributes, after its last file.
static bool TestManyFolders(const wchar_t* root){
    auto src=TestFolder(root,L"many"),dst=Join(root,L"many-copy");bool ok=src&&dst;wchar_t name[32];
    for(unsigned i=0;ok&&i<150;++i){wsprintfW(name,L"%u",i);auto dir=TestFolder(src,name),file=dir?Join(dir,L"f.bin"):nullptr;ok=file&&(i%3==0||Fixture(file,static_cast<BYTE>(i),900+i));if(ok){Stamp(dir,2004);SetFileAttributesW(dir,FILE_ATTRIBUTE_HIDDEN);}Release(file);Release(dir);}
    auto j=NewJob();ok=ok&&j&&AddTask(j,src,dst);if(ok){Stamp(src,2003);ok=ScanJob(j);if(ok)RunJob(j);ok=ok&&j->copied==100&&j->directories==151&&!j->errors&&WrittenIn(dst,2003);}FreeJob(j);
    for(unsigned i=0;ok&&i<150;++i){wsprintfW(name,L"%u",i);auto from=Join(src,name),to=Join(dst,name),a=Join(from,L"f.bin"),b=Join(to,L"f.bin");ok=WrittenIn(to,2004)&&(GetFileAttributesW(to)&FILE_ATTRIBUTE_HIDDEN)&&(i%3==0?!Exists(b):SameData(a,b));Release(from);Release(to);Release(a);Release(b);}
    Release(src);Release(dst);return ok;
}
// The retry list takes 50,000 items, sees the same path in other letters as the same item, and stays quick.
static bool TestManyFailures(){
    FailedItem* list=nullptr,*more=nullptr;bool ok=true;wchar_t name[40];
    auto add=[&](FailedItem*& to,const wchar_t* format,unsigned i){auto f=static_cast<FailedItem*>(Allocate(sizeof(FailedItem)));if(!f){ok=false;return;}wsprintfW(name,format,i);f->source=Duplicate(name);f->destination=Duplicate(name);f->error=i;f->next=to;to=f;};
    for(unsigned i=0;i<50000;++i)add(more,L"C:\\a\\%u.txt",i);
    const DWORD start=GetTickCount();ok=MergeFailures(list,more)&&ok&&!more&&CountFailures(list)==50000;
    add(more,L"c:\\A\\%u.TXT",7);more->error=99;ok=MergeFailures(list,more)&&ok&&CountFailures(list)==50000;
    bool found=false;for(auto f=list;f;f=f->next)found=found||(f->error==99&&Equal(f->source,L"C:\\a\\7.txt"));
    add(more,L"C:\\b\\%u.txt",1);ok=!MergeFailures(list,more)&&ok&&found&&!more&&CountFailures(list)==50000&&GetTickCount()-start<5000;
    FreeFailures(list);return ok;
}
// With a category chosen, copied and passed-over bytes together reach the planned bytes.
static bool TestFilterProgress(const wchar_t* root){
    auto src=TestFolder(root,L"category"),dst=Join(root,L"category-copy"),a=src?Join(src,L"a.pdf"):nullptr,b=src?Join(src,L"b.exe"):nullptr;auto j=NewJob();
    bool ok=dst&&a&&b&&Fixture(a,1,700)&&Fixture(b,2,9000)&&j&&AddTask(j,src,dst)&&ScanJob(j);if(ok){j->filter=L"*.pdf";RunJob(j);ok=j->copied==1&&j->filtered==1&&j->completedBytes==700&&j->completedBytes+j->skippedBytes==j->plannedBytes;}
    FreeJob(j);Release(src);Release(dst);Release(a);Release(b);return ok;
}
// A copy brings everything: links by what they lead to, and files other programs have open.
static bool TestCopyEverything(const wchar_t* root) {
    auto base=TestFolder(root,L"everything"); const std::wstring b=base?base:L"",src=b+L"\\user",out=b+L"\\out"; Release(base); const auto p=[](const std::wstring& s){return s.c_str();};
    for (const auto& d:{src,src+L"\\real",b+L"\\outside",b+L"\\gone"}) CreateDirectoryW(p(d),nullptr);
    bool ok=Fixture(p(src+L"\\real\\in.txt"),1,500)&&Fixture(p(b+L"\\outside\\photo.jpg"),2,900)&&Fixture(p(src+L"\\open.log"),3,700)&&Fixture(p(src+L"\\twin.txt"),4,100)&&CreateHardLinkW(p(src+L"\\twin2.txt"),p(src+L"\\twin.txt"),nullptr);
    if (!CreateSymbolicLinkW(p(src+L"\\toOutside"),p(b+L"\\outside"),SYMBOLIC_LINK_FLAG_DIRECTORY)) return ok; // needs administrator rights
    ok=ok&&CreateSymbolicLinkW(p(src+L"\\toPhoto.jpg"),p(b+L"\\outside\\photo.jpg"),0)&&CreateSymbolicLinkW(p(src+L"\\toReal"),p(src+L"\\real"),SYMBOLIC_LINK_FLAG_DIRECTORY)&&
        CreateSymbolicLinkW(p(src+L"\\real\\loop"),p(src),SYMBOLIC_LINK_FLAG_DIRECTORY)&&CreateSymbolicLinkW(p(src+L"\\dead"),p(b+L"\\gone"),SYMBOLIC_LINK_FLAG_DIRECTORY)&&CreateSymbolicLinkW(p(src+L"\\wide"),p(b),SYMBOLIC_LINK_FLAG_DIRECTORY)&&RemoveDirectoryW(p(b+L"\\gone"));
    HANDLE writer=CreateFileW(p(src+L"\\open.log"),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    HANDLE grow=CreateFileW(p(src+L"\\twin.txt"),FILE_APPEND_DATA,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr); DWORD n=0; ok=ok&&writer!=INVALID_HANDLE_VALUE&&grow!=INVALID_HANDLE_VALUE&&WriteFile(grow,"more",4,&n,nullptr); CloseHandle(grow);
    auto j=NewJob(); if (j) j->verify=true; ok=ok&&j&&AddTask(j,p(src),p(out))&&ScanJob(j)&&j->scanSkipped==2; // dead and wide
    if (ok) { ReadOpenFiles=true; RunJob(j); ReadOpenFiles=false; CloseHandle(writer); writer=INVALID_HANDLE_VALUE;
        const bool made=j->errors==0&&j->skipped==2&&!j->canceled,data=SameData(p(src+L"\\open.log"),p(out+L"\\open.log"))&&SameData(p(src+L"\\twin.txt"),p(out+L"\\twin2.txt"))&&SameData(p(src+L"\\real\\in.txt"),p(out+L"\\real\\in.txt"));
        // What is outside comes along as real files.
        const bool outside=SameData(p(b+L"\\outside\\photo.jpg"),p(out+L"\\toOutside\\photo.jpg"))&&!(GetFileAttributesW(p(out+L"\\toOutside"))&FILE_ATTRIBUTE_REPARSE_POINT)&&SameData(p(b+L"\\outside\\photo.jpg"),p(out+L"\\toPhoto.jpg"));
        const bool none=!Exists(p(out+L"\\real\\loop"))&&!Exists(p(out+L"\\dead"))&&!Exists(p(out+L"\\wide"));
        // Moved elsewhere, the link in the copy still leads into the copy.
        const std::wstring later=b+L"\\later"; const bool link=(GetFileAttributesW(p(out+L"\\toReal"))&FILE_ATTRIBUTE_REPARSE_POINT)&&GetFileAttributesW(p(out+L"\\toReal"))!=INVALID_FILE_ATTRIBUTES&&MoveFileW(p(out),p(later))&&SameData(p(src+L"\\real\\in.txt"),p(later+L"\\toReal\\in.txt"));
        ok=made&&data&&outside&&none&&link; if (!ok) { char t[200]; wsprintfA(t,"DETAIL: copy everything: errors %u skipped %u made %d data %d outside %d none %d link %d\r\n",j->errors,j->skipped,made,data,outside,none,link); Report(t); }
    }
    if (writer!=INVALID_HANDLE_VALUE) CloseHandle(writer);
    FreeJob(j); return ok;
}
// Between the count and the copy a file can disappear (an error), change or appear (both are copied).
static void RemoveCommittedFixture(const wchar_t* path) { DeleteFileW(path); }
static bool TestTransferManifest(const wchar_t* root) {
    auto src=TestFolder(root,L"manifest"),dst=Join(root,L"manifest-copy"),a=src?Join(src,L"a.bin"):nullptr,
         b=src?Join(src,L"b.bin"):nullptr,c=src?Join(src,L"c.bin"):nullptr,d=src?Join(src,L"new.bin"):nullptr;
    auto j=NewJob(); bool ok=src&&dst&&a&&b&&c&&d&&j&&Fixture(a,1,100)&&Fixture(b,2,200)&&Fixture(c,3,300)&&
        AddTask(j,src,dst)&&ScanJob(j);
    if(ok) {
        ok=DeleteFileW(b)&&Fixture(c,4,301)&&Fixture(d,5,400);
        RunJob(j);
        auto ca=Join(dst,L"a.bin"),cb=Join(dst,L"b.bin"),cc=Join(dst,L"c.bin"),cd=Join(dst,L"new.bin");
        ok=ok&&j->copied==3&&j->errors==1&&ca&&cb&&cc&&cd&&SameData(a,ca)&&!Exists(cb)&&SameData(c,cc)&&SameData(d,cd)&&j->plannedFiles==4; // what is there now is copied, only the lost file is an error
        Release(ca);Release(cb);Release(cc);Release(cd);
    }
    FreeJob(j);
    auto target=Join(root,L"manifest-removed.bin");j=NewJob();
    if(ok&&j&&target&&AddTask(j,a,target)&&ScanJob(j)) {
        j->isRetry=true; AfterCommit=RemoveCommittedFixture; RunJob(j); AfterCommit=nullptr;
        ok=j->copied==1&&j->errors>=1&&!Exists(target)&&Exists(a);
    } else ok=false;
    FreeJob(j);
    auto good=Join(root,L"manifest-good.bin");j=NewJob();
    if(ok&&j&&good&&AddTask(j,a,good)&&ScanJob(j)) { RunJob(j); ok=j->copied==1&&!j->errors&&SameData(a,good); } else ok=false;
    FreeJob(j);
    auto conflict=Join(root,L"manifest-conflict.bin"),conflictBoth=Join(root,L"manifest-conflict (1).bin");j=NewJob();
    if(ok&&j&&conflict&&conflictBoth&&Fixture(conflict,88,99)&&AddTask(j,a,conflict)&&ScanJob(j)) {
        j->conflictChoice=ConflictChoice::KeepBoth;RunJob(j);ok=j->copied==1&&!j->errors&&SameData(a,conflictBoth)&&!SameData(a,conflict);
    } else ok=false;
    FreeJob(j);
    j=NewJob();if(ok&&j&&AddTask(j,a,conflict)&&ScanJob(j)) { RunJob(j);ok=!j->errors&&j->skipped==1&&Exists(a)&&!SameData(a,conflict); } else ok=false;
    FreeJob(j);
    auto moved=Join(root,L"manifest-moved.bin");j=NewJob();
    if(ok&&j&&moved&&AddTask(j,a,moved)&&ScanJob(j)) { j->moving=true;RunJob(j);ok=j->moved==1&&!j->errors&&!Exists(a)&&SameData(good,moved); } else ok=false;
    FreeJob(j);
    Release(moved);Release(conflict);Release(conflictBoth);Release(good);Release(target);Release(src);Release(dst);Release(a);Release(b);Release(c);Release(d);return ok;
}
// Delete without Windows' progress window. No FOF_ALLOWUNDO here: the test puts nothing in the Recycle Bin.
static bool TestDeleteSteps(const wchar_t* root){
    auto dir=TestFolder(root,L"delete-steps");std::vector<std::wstring> paths;bool ok=dir!=nullptr;
    for(int i=0;i<4 && ok;++i){auto p=Join(dir,(L"f"+std::to_wstring(i)+L".bin").c_str());ok=p && Fixture(p,1,50);auto shown=ok?DriveLetterPath(p):nullptr;ok=ok && shown;if(ok)paths.push_back(shown);Release(shown);Release(p);}
    const auto left=[&]{int n=0;for(const auto& p:paths)n+=Exists(p.c_str());return n;};
    auto r=recycle::run(nullptr,paths,FOF_NOCONFIRMATION|FOF_NOERRORUI,[](unsigned,unsigned){return false;});ok=ok && r.stopped && left()==4;
    unsigned last=0;r=recycle::run(nullptr,paths,FOF_NOCONFIRMATION|FOF_NOERRORUI,[&](unsigned done,unsigned total){last=total;return done<2;});ok=ok && r.stopped && left()==2 && last==4;
    r=recycle::run(nullptr,paths,FOF_NOCONFIRMATION|FOF_NOERRORUI,[](unsigned,unsigned){return true;});ok=ok && FAILED(r.error) && left()==2; // two are gone already: nothing else is touched
    std::vector<std::wstring> rest;for(const auto& p:paths)if(Exists(p.c_str()))rest.push_back(p);
    r=recycle::run(nullptr,rest,FOF_NOCONFIRMATION|FOF_NOERRORUI,[](unsigned,unsigned){return true;});ok=ok && SUCCEEDED(r.error) && !r.stopped && !r.left && left()==0;
    // Windows says nothing about a locked file inside a folder: the folder that stays must be reported.
    auto sub=TestFolder(dir,L"held"),file=sub?Join(sub,L"locked.bin"):nullptr,shown=sub?DriveLetterPath(sub):nullptr;ok=ok && file && shown && Fixture(file,1,51);
    if(ok){HANDLE lock=CreateFileW(file,GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);r=recycle::run(nullptr,{shown},FOF_NOCONFIRMATION|FOF_NOERRORUI,[](unsigned,unsigned){return true;});ok=lock!=INVALID_HANDLE_VALUE && r.left==1 && (r.stopped || FAILED(r.error)) && Exists(sub);if(lock!=INVALID_HANDLE_VALUE)CloseHandle(lock);}
    Release(shown);Release(file);Release(sub);
    Release(dir);return ok;
}
// A drive or share that is gone stops the job at the first failure; a single missing file does not.
static unsigned rootQuestions=0;static HANDLE heldPartial=INVALID_HANDLE_VALUE;
static bool RootIsGone(const wchar_t*){++rootQuestions;return false;}
static bool RootIsBack(const wchar_t*){if(heldPartial!=INVALID_HANDLE_VALUE)CloseHandle(heldPartial);heldPartial=INVALID_HANDLE_VALUE;return true;}
static bool HoldPartial(const wchar_t* path){heldPartial=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);return false;}
static bool TestLostRoot(const wchar_t* root){
    auto src=TestFolder(root,L"lost"),dst=TestFolder(root,L"lost-target"),missing=src?Join(src,L"missing.bin"):nullptr,a=src?Join(src,L"a.bin"):nullptr,missingTo=dst?Join(dst,L"missing.bin"):nullptr,to=dst?Join(dst,L"a.bin"):nullptr;
    bool ok=missing&&a&&missingTo&&to&&Fixture(a,1,500);const auto real=RootOpens;
    auto run=[&]{auto j=NewJob();ok=ok&&j&&AddTask(j,missing,missingTo)&&AddTask(j,a,to);if(ok)RunJob(j);return j;};
    RootOpens=RootIsGone;auto j=run();ok=ok&&rootQuestions==2&&j->storageDisconnected&&j->canceled&&j->errors==1&&!j->copied&&!j->last->attempted&&!Exists(to);FreeJob(j);
    RootOpens=real;j=run();ok=ok&&!j->storageDisconnected&&!j->canceled&&j->errors==1&&j->copied==1&&SameData(a,to);FreeJob(j);
    // A temporary file that cannot be deleted at once is deleted at the end of the job.
    const auto keeps=TargetKeepsStreams;TargetKeepsStreams=HoldPartial;RootOpens=RootIsBack;HoldCheckedCopy=false;ok=ok&&AddStream(a,L":notes");
    j=NewJob();ok=ok&&j&&AddTask(j,a,to)&&AddTask(j,missing,missingTo);if(ok){j->moving=j->replace=true;RunJob(j);ok=j->errors==2&&!j->moved&&j->leftovers&&Exists(a)&&NoPartials(dst);}FreeJob(j);
    RootIsBack(nullptr);TargetKeepsStreams=keeps;RootOpens=real;HoldCheckedCopy=true;
    wchar_t* all[]={src,dst,missing,a,missingTo,to};for(auto p:all)Release(p);return ok;
}
static unsigned updatesInCopy=0,updatesInCheck=0;static ULONGLONG updateHigh=0;static bool updatesFell=false;
static unsigned conflictPrompts=0;
static unsigned reviewPrompts=0;
static bool approveReview=false;
static ConflictChoice testChoice=ConflictChoice::SkipAll;
static LRESULT CALLBACK TestResponder(HWND h,UINT message,WPARAM w,LPARAM l) {
    if (message==WM_JOB_CONFLICT) {
        auto request=reinterpret_cast<ConflictRequest*>(l); ++conflictPrompts;
        request->choice=testChoice; SetEvent(request->answered); return 0;
    }
    if (message==WM_JOB_UPDATE) {
        const auto u=reinterpret_cast<JobUpdate*>(l); const bool moves=u->percent>0 && u->percent<100;
        if (wcsncmp(u->current,L"Verifying: ",11)==0) updatesInCheck+=moves; else updatesInCopy+=moves && u->completedBytes>0 && u->completedBytes<u->plannedBytes;
        updatesFell=updatesFell || u->completedBytes<updateHigh; updateHigh=u->completedBytes;
        Release(u); return 0;
    }
    if (message==WM_JOB_REVIEW) {
        auto job=reinterpret_cast<Job*>(l); ++reviewPrompts;
        job->reviewAccepted=approveReview; SetEvent(job->reviewEvent); return 0;
    }
    return DefWindowProcW(h,message,w,l);
}
static bool PumpJob(Job* job) {
    DWORD started=GetTickCount(); bool timedOut=false;
    for (;;) {
        MSG message={};
        while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
        if (WaitForSingleObject(job->thread,5)==WAIT_OBJECT_0) {
            while (PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&message); DispatchMessageW(&message); }
            return !timedOut;
        }
        if (GetTickCount()-started>15000) { timedOut=true; InterlockedExchange(&job->canceled,1); SetEvent(job->pauseEvent); }
    }
}
int RunSelfTests() {
    ReadOpenFiles=false;
    auto executable=static_cast<wchar_t*>(Allocate(PATH_LIMIT*sizeof(wchar_t)));
    auto temporary=static_cast<wchar_t*>(Allocate(PATH_LIMIT*sizeof(wchar_t)));
    if (!executable || !temporary) return 3;
    DWORD n=GetModuleFileNameW(nullptr,executable,PATH_LIMIT); if (!n || n>=PATH_LIMIT) return 3;
    wchar_t* end=const_cast<wchar_t*>(Leaf(executable)); *end=0;
    wchar_t* reportPath=Join(executable,L"Fixmere-self-test.txt"); Release(executable);
    if (!reportPath) return 3;
    report=CreateFileW(reportPath,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr); Release(reportPath);
    if (report==INVALID_HANDLE_VALUE) return 3;
    Report("Fixmere " FIXMERE_VERSION_ASCII " native self-test\r\nNo existing user files are used. Fixtures are left in a unique temporary folder.\r\n\r\n");
    n=GetTempPathW(PATH_LIMIT,temporary); if (!n || n>=PATH_LIMIT) return 3;
    wchar_t suffix[100]; wsprintfW(suffix,L"Fixmere-tests-%lu-%lu",GetCurrentProcessId(),GetTickCount());
    wchar_t* rawRoot=TestFolder(temporary,suffix); Release(temporary);
    wchar_t* root=rawRoot ? CanonicalDirectory(rawRoot) : nullptr; Release(rawRoot);
    if (!root) { Report("FAIL  Cannot create isolated fixtures\r\n"); CloseHandle(report); return 3; }

    Check(TestNativeIcons(),"folder and file icons render at 16/18/24/27/32/36 pixels and survive shared-control destruction");
    Check(TestNativeFolderTree(root),"folder tree lazily expands Unicode fixtures, avoids duplicate loading, and releases deleted node payloads");
    Check(TestToolLayouts(),"compact Search, Profile Backup and History: control bounds at 800/920 widths and 96/144/192 DPI");
#ifdef FIXMERE_SYSTEM_OVERVIEW
    Check(TestProductionReport(),"Production Report: header on top, padded labels, 80-column wrapping, SMBIOS/EDID parsing and a live sheet from this PC");
    Check(TestNativeSystemOverview(),"System Overview: grouped read-only inventory, background refresh, modeless routing, single instance and resize");
    Check(TestWebcamDetection(),"Webcams: exclude scanners, keep legacy video cameras, and report Installed No when absent");
#endif
    Check(TestStatusMessages(),"the delete limit, the favorites limit and a partly failed undo are named as what they are, and one favorite can be removed");
    Check(TestFileDates(root),"file dates use the clock offset of their own date, summer and winter");
    Check(TestFileMenus(),"file menus label Paste and Delete to match their shared commands");
    Check(TestSavedWorkspaceLayout(root),"restored single pane toggles back to the saved side-by-side layout");
    Check(TestNativeFolderTabs(root),"folder tabs: independent A/B history, ordering, all-items reset, close fallback, final tab and open-drive-in-tab");
    Check(TestNativeStorageEvents(),"synthetic volume removal plus This PC: clears stale rows, lists drives, rejects drive-root file commands, and retains history");
    Check(TestNativeTransferReview(),"review dropdown applies all conflict policies; copy verification is optional, move verification mandatory, and canceled reviews cannot accept");
    Check(TestTransferCompletionPolicies(root),"unlogged and failed log opens preserve the saved log, and filtered moves retain the cut clipboard");
    Check(TestCompletionOwnership(),"completion warnings observe detached job ownership before pumping UI messages");
    Check(TestTransferQueue(),"a transfer added while one runs is queued and starts when that one finishes");
    Check(TestSideBySide(),"transfers on different drives run together, share one card and leave a tab with their result");
    Check(TestCommandAndDriveSorting(),"Home Transfers dispatches running/completed/canceled jobs; drive sorting uses capacity, usage and free space");
    Check(TestLongKeepBoth(root),"Keep both accepts a legal 255-character filename and preserves both original files");
    Check(TestMoveRecovery(root),"failed moves retry as verified recovery copies and retain their original source");
    Check(TestTransferPolicies(root),"Transfer policies: update-if-newer, rename-to-.old, category-filtered move keeps unmatched files, folder timestamps preserved");
    Check(TestFolderAttributes(root),"copied and moved folders keep the hidden and read-only attributes; an existing folder keeps its own");
    DWORD access=0;Check(QueryFileAccess(root,access) && (access&FILE_GENERIC_READ)==FILE_GENERIC_READ,"permissions inspection evaluates owner/group/DACL successfully on a disposable directory");
    Check(TestReviewedRename(root),"reviewed rename rejects replaced objects and commits the unchanged selected object by handle");
    Check(TestSelectionRefusals(root),"a large selection refuses nested items and equal targets in any order and keeps similar names");
    Check(TestScanQueries(root),"the scan before a copy asks Windows only about the chosen item, not again about every file in it");
    Check(TestMoveCheckedOnce(root),"a move reads the copy back once and lets nobody change it before the original is deleted; a copy it cannot hold is read again");
    Check(TestConfirmation(root),"many copies are confirmed on the drive once at the end, and a failure is reported; moves and replaced files are confirmed one by one");
    Check(TestManyFolders(root),"small files of many folders are copied together and every folder keeps its times and attributes");
    Check(TestManyFailures(),"the retry list holds 50,000 failed items, merges the same path in other letters, and says when it is full");
    Check(TestDeleteSteps(root),"delete stops when asked, after the current item, and deletes the rest otherwise");
    Check(TestCopyEverything(root),"a copy brings linked folders, open files and files with two names, and makes no loop");
    Check(TestTransferManifest(root),"the check at the end finds lost files, and files that changed or appeared after the count are copied");
    Check(TestFilterProgress(root),"files outside the chosen category count as passed, so the progress reaches the end");
    auto inRoot=Join(root,L"x"); const bool streams=inRoot && TargetKeepsStreams(inRoot); Release(inRoot); // not on FAT
    if (!streams) Skip("lost storage and lost extra data: the fixtures need a filesystem with named streams"); else {
    Check(TestLostRoot(root),"a job stops when its drive or share is gone, and a temporary file left behind is deleted at the end");
    Check(TestStreamlessTarget(root),"a copy to a target without named streams counts the lost mark and extra data; a move with other extra data keeps the original"); }
    Check(TestMultiRename(root),"multi-rename swaps two names, undoes them, and puts every name back when one item cannot be renamed");
    Check(TestParentPin(root),"retained directory data-access handles prevent parent replacement until release");
    Check(TestRetryQueue(root),"partial directory failures queue only the failed leaf, deduplicate it, retry it alone and retain unattempted canceled work");
    Check(TestShellPaths(),"Shell file lists, drag feedback and one-time drop destination capture");
    Check(TestCompareCopy(root),"Compare queues only the reported rows in each direction and copies nested files to their relative destinations");
    Check(TestToolOperations(root),"recursive wildcard search, permanent deletion, cancellation and locked-object protection in isolated fixtures");
    Check(TestFileCommands(root),"shared button/drop/paste job builder, move-skip/source-lock protection, verified file/tree moves and move cancellation");
    Check(TestFolderSizes(root),"folder sizes: whole tree counted, links not counted twice, unreadable folders marked");
    Check(Within(L"C:\\Data",L"c:\\data"),"case-insensitive same-directory detection");
    Check(Within(L"C:\\Data\\child",L"C:\\Data"),"descendant directory detected");
    Check(!Within(L"C:\\Database",L"C:\\Data"),"similar sibling name is not a descendant");
    Check(Within(L"C:\\Data\\child\\",L"C:\\Data\\"),"trailing separators handled");
    Check(Within(L"C:\\DATA\\child",L"C:\\data"),"case-insensitive descendant detection");
    Check(!Within(L"D:\\Data",L"C:\\Data"),"different drive is not a descendant");
    Check(IsSafeName(L"Fixture - backup 2026"),"ordinary folder name accepted");
    Check(IsSafeName(L"m\u00fc\u015fteri.txt"),"Unicode filename accepted");
    Check(!IsSafeName(L"..\\escape"),"path traversal in names rejected");
    Check(!IsSafeName(L"CON.txt") && !IsSafeName(L"LPT1"),"reserved device names rejected");
    Check(!IsSafeName(L"trailing. ") && !IsSafeName(L"bad:name"),"ambiguous or stream-like rename rejected");

    wchar_t* source=Join(root,L"source.bin"),*target=Join(root,L"target.bin"),*other=Join(root,L"other.bin");
    Check(source && target && other && Fixture(source,11),"binary fixture created");
    Job* j=NewJob(); bool ok=j && CopyNode(j,source,target);
    Check(ok && j->copied==1 && j->errors==0 && SameData(source,target),"verified binary copy preserves every byte"); FreeJob(j);
    HANDLE sh=CreateFileW(source,FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr),th=CreateFileW(target,FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    FILETIME sc={},sw={},tc={},tw={}; bool times=sh!=INVALID_HANDLE_VALUE && th!=INVALID_HANDLE_VALUE && GetFileTime(sh,&sc,nullptr,&sw) && GetFileTime(th,&tc,nullptr,&tw);
    Check(times && CompareFileTime(&sw,&tw)==0 && CompareFileTime(&sc,&tc)==0,"file creation and modification timestamps preserved");
    if (sh!=INVALID_HANDLE_VALUE) CloseHandle(sh);
    if (th!=INVALID_HANDLE_VALUE) CloseHandle(th);

    Check(Fixture(other,93),"different-content fixture created");
    j=NewJob(); ok=j && CopyNode(j,other,target);
    Check(ok && j->skipped==1 && j->copied==0 && SameData(source,target),"default conflict policy leaves existing target untouched"); FreeJob(j);
    j=NewJob(); if (j) j->replace=true; ok=j && CopyNode(j,other,target);
    Check(ok && j->copied==1 && SameData(other,target),"explicit replacement commits verified content"); FreeJob(j);
    Check(!SameData(source,target),"byte verifier detects different content");
    wchar_t* alongside=Join(root,L"target (1).bin");
    j=NewJob(); if (j) j->conflictChoice=ConflictChoice::KeepBoth;
    ok=j && CopyNode(j,source,target);
    Check(ok && j->copied==1 && alongside && SameData(source,alongside) && SameData(other,target),"keep-both policy creates a numbered copy and preserves the existing target"); FreeJob(j);

    wchar_t* unicode=Join(root,L"m\u00fc\u015fteri-\u8cc7\u6599.txt"),*unicodeTarget=Join(root,L"kopya-\u00e9.txt");
    j=NewJob(); ok=unicode && unicodeTarget && Fixture(unicode,23,177) && j && CopyNode(j,unicode,unicodeTarget);
    Check(ok && SameData(unicode,unicodeTarget),"Unicode source and target filenames copy correctly"); FreeJob(j);

    WNDCLASSW responderClass={}; responderClass.hInstance=GetModuleHandleW(nullptr); responderClass.lpfnWndProc=TestResponder; responderClass.lpszClassName=L"FixmereSelfTestResponder";
    RegisterClassW(&responderClass);
    HWND responder=CreateWindowExW(0,responderClass.lpszClassName,L"",0,0,0,0,0,nullptr,nullptr,responderClass.hInstance,nullptr);
    conflictPrompts=0; testChoice=ConflictChoice::SkipAll; j=NewJob();
    if (j && responder && AddTask(j,source,target) && AddTask(j,source,unicodeTarget)) {
        j->window=responder; j->askOnConflict=true; j->thread=CreateThread(nullptr,0,RunJob,j,0,nullptr);
    }
    ok=j && j->thread && PumpJob(j);
    Check(ok && conflictPrompts==1 && j->skipped==2 && j->copied==0 && SameData(other,target) && SameData(unicode,unicodeTarget),"one conflict answer applies to two conflicts in the same job"); FreeJob(j);
    conflictPrompts=0; testChoice=ConflictChoice::OverwriteAll; j=NewJob(); wchar_t* over=Join(root,L"over.bin"),*over2=Join(root,L"over2.bin");
    ok=over && over2 && Fixture(over,41,77) && Fixture(over2,42,99) && j && responder && AddTask(j,source,over) && AddTask(j,source,over2);
    if (ok) { j->window=responder; j->askOnConflict=true; j->thread=CreateThread(nullptr,0,RunJob,j,0,nullptr); }
    ok=ok && j->thread && PumpJob(j);
    Check(ok && conflictPrompts==1 && j->copied==2 && !j->errors && SameData(source,over) && SameData(source,over2),"Overwrite all, chosen once, replaces every file that already exists"); FreeJob(j);
    Check(over && over2 && TestConflictWindow(over,over2),"every answer of the File already exists window reaches the transfer, and closing it cancels"); Release(over); Release(over2);
    Check(TestDetailWindows(),"a transfer log reads in plain words, failed files can be retried from it, and Permissions and Help open");
    conflictPrompts=0; testChoice=ConflictChoice::Cancel; j=NewJob();
    if (j && responder && AddTask(j,source,target)) {
        j->window=responder; j->askOnConflict=true; j->thread=CreateThread(nullptr,0,RunJob,j,0,nullptr);
    }
    ok=j && j->thread && PumpJob(j);
    Check(ok && conflictPrompts==1 && j->canceled && j->copied==0 && SameData(other,target),"canceling the first conflict stops the job without replacing the target"); FreeJob(j);

    wchar_t* directory=TestFolder(root,L"tree"),*treeTarget=Join(root,L"tree-copy");
    wchar_t* nested=directory ? TestFolder(directory,L"nested") : nullptr,*empty=directory ? TestFolder(directory,L"empty") : nullptr;
    wchar_t* nestedFile=nested ? Join(nested,L"payload.bin") : nullptr;
    j=NewJob(); ok=j && directory && treeTarget && nested && empty && nestedFile && Fixture(nestedFile,22,3111) && CopyNode(j,directory,treeTarget);
    wchar_t* copiedNested=treeTarget ? Join(treeTarget,L"nested\\payload.bin") : nullptr,*copiedEmpty=treeTarget ? Join(treeTarget,L"empty") : nullptr;
    Check(ok && j->copied==1 && j->directories==3 && copiedNested && SameData(nestedFile,copiedNested) && copiedEmpty && Exists(copiedEmpty),"nested and empty folders copied"); FreeJob(j);
    wchar_t* scanTarget=Join(root,L"preflight-only");
    j=NewJob(); ok=j && scanTarget && AddTask(j,directory,scanTarget) && ScanJob(j);
    Check(ok && j->plannedFiles==1 && j->plannedDirectories==3 && j->plannedBytes==3111 && j->collisions==0 && j->scanErrors==0 && !Exists(scanTarget),"preflight counts nested data and empty folders without creating a destination"); FreeJob(j);
    j=NewJob(); ok=j && AddTask(j,directory,treeTarget) && ScanJob(j);
    Check(ok && j->collisions==1 && j->plannedFiles==1 && j->plannedBytes==3111 && SameData(nestedFile,copiedNested),"preflight reports existing-file collisions without changing them"); FreeJob(j);
    reviewPrompts=0; approveReview=false; j=NewJob();
    if (j && responder && AddTask(j,directory,scanTarget)) {
        j->preflight=true; j->window=responder; j->thread=CreateThread(nullptr,0,RunJob,j,0,nullptr);
    }
    ok=j && j->thread && PumpJob(j);
    Check(ok && reviewPrompts==1 && j->canceled && j->copied==0 && !Exists(scanTarget),"declining preflight review creates no destination and copies nothing"); FreeJob(j);
    reviewPrompts=0; approveReview=true; j=NewJob();
    if (j && responder && AddTask(j,directory,scanTarget)) {
        j->preflight=true; j->window=responder; j->thread=CreateThread(nullptr,0,RunJob,j,0,nullptr);
    }
    ok=j && j->thread && PumpJob(j);
    Check(ok && reviewPrompts==1 && !j->canceled && j->copied==1 && Exists(scanTarget),"approving preflight review allows the verified transfer"); FreeJob(j);
    auto bigFile=Join(root,L"large-file.bin"),bigTarget=Join(root,L"large-copy.bin"); j=NewJob(); ok=false; updatesInCopy=updatesInCheck=0; updateHigh=0; updatesFell=false;
    if (j && responder && bigFile && bigTarget && Fixture(bigFile,5,16*BUFFER_SIZE) && AddTask(j,bigFile,bigTarget)) {
        UpdateInterval=0; j->plannedBytes=16*BUFFER_SIZE; j->window=responder; j->thread=CreateThread(nullptr,0,RunJob,j,0,nullptr);
        ok=j->thread && PumpJob(j) && j->copied==1 && updatesInCopy && updatesInCheck>=10 && !updatesFell && updateHigh==16*BUFFER_SIZE; UpdateInterval=120;
    }
    Check(ok,"one large file shows its bytes while it is copied and a moving bar while it is checked"); FreeJob(j); Release(bigFile); Release(bigTarget);
    if (responder) DestroyWindow(responder);
    Release(scanTarget);
    wchar_t* selfChild=directory ? Join(directory,L"must-not-exist") : nullptr;
    j=NewJob(); ok=j && selfChild && CopyNode(j,directory,selfChild);
    Check(!ok && j && j->errors==1 && !Exists(selfChild),"copying a directory into itself rejected before creation"); FreeJob(j);
    j=NewJob(); ok=j && CopyNode(j,source,source);
    Check(!ok && j && j->errors==1 && Exists(source),"copying a file onto itself rejected"); FreeJob(j);

    wchar_t* hardlink=Join(root,L"hardlink.bin");
    if (hardlink && CreateHardLinkW(hardlink,source,nullptr)) {
        j=NewJob(); if (j) j->replace=true; ok=j && CopyNode(j,source,hardlink);
        Check(!ok && j && j->errors==1 && SameData(source,hardlink),"hard-link alias cannot overwrite the source"); FreeJob(j);
    } else Skip("hard-link fixture unavailable on this filesystem");

    wchar_t* canceled=Join(root,L"canceled.bin");
    j=NewJob(); if (j) InterlockedExchange(&j->canceled,1); ok=j && CopyNode(j,source,canceled);
    Check(!ok && !Exists(canceled),"canceled job creates no target"); FreeJob(j);
    wchar_t* large=Join(root,L"large.bin"); Check(large && Fixture(large,44,8*1024*1024),"large transfer fixture created");
    j=NewJob(); if (j) j->testCancelOnProgress=true; ok=j && CopyNode(j,large,canceled);
    Check(!ok && j && j->canceled && !Exists(canceled) && NoPartials(root),"mid-copy cancellation removes only its temporary file"); FreeJob(j);

    wchar_t* paused=Join(root,L"paused.bin"); j=NewJob();
    if (j && paused && AddTask(j,source,paused)) { ResetEvent(j->pauseEvent); j->thread=CreateThread(nullptr,0,RunJob,j,0,nullptr); }
    bool held=j && j->thread && WaitForSingleObject(j->thread,80)==WAIT_TIMEOUT && !Exists(paused);
    Check(held,"paused job waits without writing a target");
    if (j) SetEvent(j->pauseEvent);
    ok=j && j->thread && WaitForSingleObject(j->thread,15000)==WAIT_OBJECT_0;
    Check(ok && j->copied==1 && SameData(source,paused),"resuming a paused job completes copying");
    if (!ok && j) { InterlockedExchange(&j->canceled,1); SetEvent(j->pauseEvent); if (j->thread) WaitForSingleObject(j->thread,INFINITE); }
    FreeJob(j);

    HANDLE exclusive=CreateFileW(source,GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    j=NewJob(); if (j) j->replace=true; ok=j && CopyNode(j,source,target);
    Check(exclusive!=INVALID_HANDLE_VALUE && !ok && j && j->errors==1 && SameData(other,target),"locked source fails without replacing an existing destination");
    bool queued=j && j->failures && Equal(j->failures->source,source) && Equal(j->failures->destination,target) && CountFailures(j->failures)==1;
    Check(queued,"failed copy records exactly its source, destination and error for manual retry");
    if (exclusive!=INVALID_HANDLE_VALUE) CloseHandle(exclusive);
    Job* retry=NewJob();
    if (retry && queued) {
        retry->isRetry=true; retry->replace=true;
        if (AddTask(retry,j->failures->source,j->failures->destination)) RunJob(retry);
    }
    Check(retry && retry->first && retry->first->attempted && retry->first->recovered && retry->copied==1 && retry->errors==0 &&
        retry->completedBytes==200003 && SameData(source,target),"retry after unlock revalidates the original destination and copies successfully");
    FreeJob(retry);
    FreeJob(j);

    wchar_t* missing=Join(root,L"missing\\cannot-copy.bin");
    j=NewJob(); ok=j && CopyNode(j,source,missing);
    Check(!ok && j && j->errors==1 && !Exists(missing) && NoPartials(root),"destination errors are counted without leaving a partial file"); FreeJob(j);

    wchar_t* readonly=Join(root,L"readonly.bin");
    bool readonlyMade=readonly && Fixture(readonly,88,17) && SetFileAttributesW(readonly,FILE_ATTRIBUTE_READONLY);
    j=NewJob(); if (j) j->replace=true; ok=j && readonlyMade && CopyNode(j,source,readonly);
    Check(readonlyMade && !ok && j && j->errors==1 && Exists(readonly) && NoPartials(root),"read-only conflict keeps the old target and cleans up the temporary copy"); FreeJob(j);
    if (readonly) SetFileAttributesW(readonly,FILE_ATTRIBUTE_NORMAL);

    wchar_t* streamSrc=Join(root,L"streams.bin"),*streamDst=Join(root,L"streams-copy.bin");
    wchar_t* namedSrc=streamSrc ? Join(root,L"streams.bin:notes") : nullptr,*namedDst=streamDst ? Join(root,L"streams-copy.bin:notes") : nullptr;
    const bool namedStreams=streamSrc && streamDst && namedSrc && namedDst && Fixture(streamSrc,21,21) && Fixture(namedSrc,54,54);
    if (namedStreams) {
        j=NewJob(); ok=j && CopyNode(j,streamSrc,streamDst);
        Check(ok && j->copied==1 && SameData(namedSrc,namedDst),"named data stream copied and verified"); FreeJob(j);
    } else Skip("named streams unavailable on this filesystem");

    auto marked=Join(root,L"marked.bin"),mark=Join(root,L"marked.bin:Zone.Identifier");
    auto copiedMark=Join(root,L"marked-copy.bin:Zone.Identifier"),movedMark=Join(root,L"marked-move.bin:Zone.Identifier");
    auto copiedFile=Join(root,L"marked-copy.bin"),movedFile=Join(root,L"marked-move.bin");
    if(namedStreams) {
        const char zone[]="[ZoneTransfer]\r\nZoneId=3\r\nHostUrl=https://example.org/file\r\n";
        HANDLE ads=Fixture(marked,21,21)?CreateFileW(mark,GENERIC_WRITE,0,nullptr,CREATE_NEW,0,nullptr):INVALID_HANDLE_VALUE;
        DWORD written=0;
        ok=ads!=INVALID_HANDLE_VALUE && WriteFile(ads,zone,sizeof(zone)-1,&written,nullptr) && written==sizeof(zone)-1;
        if(ads!=INVALID_HANDLE_VALUE)CloseHandle(ads);
        j=NewJob(); if(j)j->verify=true;
        Check(ok && j && CopyNode(j,marked,copiedFile) && SameData(mark,copiedMark),"Fixmere Files copy preserves Zone.Identifier bytes");
        FreeJob(j);
        j=NewJob(); if(j)j->moving=j->verify=true;
        Check(ok && j && CopyNode(j,marked,movedFile) && !Exists(marked) && SameData(copiedMark,movedMark),"Fixmere Files move preserves Zone.Identifier bytes");
        FreeJob(j);
    } else Skip("Zone.Identifier transfer fixture requires a filesystem with named streams");
    Release(marked); Release(mark); Release(copiedFile); Release(copiedMark); Release(movedFile); Release(movedMark);

    wchar_t* symbolic=Join(root,L"source-link");
    if (symbolic && CreateSymbolicLinkW(symbolic,source,2)) {
        wchar_t* linkDst=Join(root,L"link-copy"); j=NewJob(); ok=j && CopyNode(j,symbolic,linkDst);
        Check(ok && j && !j->skipped && SameData(source,linkDst),"a chosen link is copied as the file it leads to"); FreeJob(j);
        wchar_t* linkMoved=Join(root,L"link-moved"); j=NewJob(); if (j) j->moving=j->verify=true; ok=j && CopyNode(j,symbolic,linkMoved);
        Check(!ok && j && j->skipped==1 && !Exists(linkMoved) && Exists(symbolic),"a move leaves links where they are"); FreeJob(j); Release(linkDst); Release(linkMoved);
    } else Skip("symbolic-link fixture unavailable in this environment");

    wchar_t segment[101]; for (unsigned i=0;i<100;++i) segment[i]=L'a'; segment[100]=0;
    wchar_t* longA=TestFolder(root,segment),*longB=longA ? TestFolder(longA,segment) : nullptr,*longC=longB ? TestFolder(longB,segment) : nullptr;
    wchar_t* longSource=longC ? Join(longC,L"unicode-\u015f.bin") : nullptr,*longTarget=Join(root,L"longpath-copy.bin");
    j=NewJob(); ok=j && longSource && longTarget && Fixture(longSource,78,1922) && CopyNode(j,longSource,longTarget);
    Check(ok && SameData(longSource,longTarget),"source path longer than 260 characters supported"); FreeJob(j);
    Check(NoPartials(root),"all completed or failed test copies leave no temporary files");

    wchar_t summary[256],a[32],b[32],c[32]; Number(a,32,passed); Number(b,32,failed); Number(c,32,skipped);
    wsprintfW(summary,L"\r\n%s passed, %s failed, %s skipped\r\n",a,b,c);
    char utf8[1024]; WideCharToMultiByte(CP_UTF8,0,summary,-1,utf8,1024,nullptr,nullptr); Report(utf8);
    Report("Fixture directory: ");
    int bytes=WideCharToMultiByte(CP_UTF8,0,root,-1,nullptr,0,nullptr,nullptr);
    auto path8=static_cast<char*>(Allocate(static_cast<SIZE_T>(bytes)));
    if (path8) { WideCharToMultiByte(CP_UTF8,0,root,-1,path8,bytes,nullptr,nullptr); Report(path8); Release(path8); }
    Report("\r\n"); FlushFileBuffers(report); CloseHandle(report); report=INVALID_HANDLE_VALUE;
    wchar_t* pointers[]={root,source,target,other,alongside,unicode,unicodeTarget,directory,treeTarget,nested,empty,nestedFile,copiedNested,copiedEmpty,selfChild,hardlink,canceled,large,paused,missing,readonly,streamSrc,streamDst,namedSrc,namedDst,symbolic,longA,longB,longC,longSource,longTarget};
    for (auto p:pointers) Release(p);
    return failed ? 1 : 0;
}
