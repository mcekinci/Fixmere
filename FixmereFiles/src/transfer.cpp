#include "../../resources/build_version.hpp"
#include "fixmere.hpp"
#include "progress_math.hpp"
#include "name_patterns.hpp"
#include "folder_compare.hpp"
#include <winioctl.h>
#include <set>
#include <map>
#include <string>
#include <new>
#include "copy_everything.hpp"

static volatile LONG nextJobId=0;
struct FailureOrder {
    bool operator()(const FailedItem* a,const FailedItem* b) const {
        const int source=CompareStringOrdinal(a->source,-1,b->source,-1,TRUE);
        return source!=CSTR_EQUAL ? source==CSTR_LESS_THAN : CompareStringOrdinal(a->destination,-1,b->destination,-1,TRUE)==CSTR_LESS_THAN;
    }
};
struct FailureIndex { std::set<FailedItem*,FailureOrder> items; };

// The reviewed tree, not just its total bytes. Keys retain exact spelling (NTFS can
// have case-sensitive directories). Only the job thread changes entries; small-file
// workers read the snapshot while the job thread waits for them.
enum class ManifestState { Pending, Done, Skipped, Failed };
struct ManifestEntry {
    DWORD attributes;
    ULONGLONG size;
    FILETIME written;
    ManifestState state=ManifestState::Pending;
    std::wstring actual;
};
using ManifestKey=std::pair<std::wstring,std::wstring>;
struct TransferManifest { std::map<ManifestKey,ManifestEntry> entries; };
static ManifestEntry* ManifestFind(const Job* j,const wchar_t* src,const wchar_t* dst) {
    if (!j->manifest || !src || !dst) return nullptr;
    auto at=j->manifest->entries.find({src,dst});
    return at==j->manifest->entries.end() ? nullptr : &at->second;
}
static bool ManifestAdd(Job* j,const wchar_t* src,const wchar_t* dst,const WIN32_FILE_ATTRIBUTE_DATA& data) {
    try {
        ManifestEntry e={data.dwFileAttributes,(static_cast<ULONGLONG>(data.nFileSizeHigh)<<32)|data.nFileSizeLow,data.ftLastWriteTime};
        if (j->manifest->entries.emplace(ManifestKey{src,dst},std::move(e)).second) return true;
    } catch (...) {}
    j->manifestIncomplete=true; return false;
}
static void ManifestSet(Job* j,const wchar_t* src,const wchar_t* dst,ManifestState state,const wchar_t* actual=nullptr) {
    if (!j->manifest) return;
    try {
        if (auto e=ManifestFind(j,src,dst)) {
            // A later metadata/deletion error must not hide an earlier failure.
            if (e->state==ManifestState::Failed) return;
            if (actual && !Equal(actual,dst)) e->actual=actual;
            e->state=state;
        }
    } catch (...) { j->manifestIncomplete=true; }
}
static bool ManifestMatches(const Job* j,const wchar_t* src,const wchar_t* dst,DWORD attributes,ULONGLONG size,const FILETIME& written) {
    if (!j->manifest) return true;
    try {
        const auto e=ManifestFind(j,src,dst);
        return e && ((e->attributes^attributes)&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_ENCRYPTED))==0 && e->size==size && CompareFileTime(&e->written,&written)==0;
    } catch (...) { return false; }
}
// The item is copied as it is now. What the count did not know is noted, and the totals follow. quiet: a file with a second
// name, for which a folder listing may show an old size and time although nothing changed.
static void ManifestNow(Job* j,const wchar_t* src,const wchar_t* dst,const BY_HANDLE_FILE_INFORMATION& info,bool quiet=false) {
    if (!j->manifest) return;
    const bool folder=(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
    const ULONGLONG size=folder ? 0 : (static_cast<ULONGLONG>(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    if (auto e=ManifestFind(j,src,dst)) {
        if (folder || ManifestMatches(j,src,dst,info.dwFileAttributes,size,info.ftLastWriteTime)) return;
        j->plannedBytes=j->plannedBytes>e->size ? SaturatingSizeAdd(j->plannedBytes-e->size,size) : size;
        e->attributes=info.dwFileAttributes; e->size=size; e->written=info.ftLastWriteTime;
        if (!quiet) Log(j,L"CHANGED_SINCE_COUNT",src);
        return;
    }
    WIN32_FILE_ATTRIBUTE_DATA data={}; data.dwFileAttributes=info.dwFileAttributes; data.ftLastWriteTime=info.ftLastWriteTime; data.nFileSizeHigh=static_cast<DWORD>(size>>32); data.nFileSizeLow=static_cast<DWORD>(size);
    if (!ManifestAdd(j,src,dst,data)) return; // reported at the end
    if (folder) ++j->plannedDirectories; else { ++j->plannedFiles; j->plannedBytes=SaturatingSizeAdd(j->plannedBytes,size); }
    Log(j,L"NEW_SINCE_COUNT",src);
}
static CopyExtras* Extras(Job* j) { if (!j->extras && !j->moving) j->extras=new(std::nothrow) CopyExtras; return j->moving ? nullptr : j->extras; }

Job* NewJob() {
    auto j=static_cast<Job*>(Allocate(sizeof(Job)));
    if (!j) return nullptr;
    j->id=static_cast<unsigned>(InterlockedIncrement(&nextJobId));
    j->pauseEvent=CreateEventW(nullptr,TRUE,TRUE,nullptr);
    j->reviewEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    j->log=INVALID_HANDLE_VALUE; j->destinationPin=INVALID_HANDLE_VALUE;
    j->verify=true;
    j->bufferA=static_cast<BYTE*>(Allocate(BUFFER_SIZE));
    j->bufferB=static_cast<BYTE*>(Allocate(BUFFER_SIZE+DISK_ALIGNMENT));
    if (!j->pauseEvent || !j->reviewEvent || !j->bufferA || !j->bufferB) { FreeJob(j); return nullptr; }
    return j;
}
void FreeJob(Job* j) {
    if (!j) return;
    Task* p=j->first;
    while (p) { Task* next=p->next; Release(p->source); Release(p->destination); Release(p); p=next; }
    if (j->pauseEvent) CloseHandle(j->pauseEvent);
    if (j->reviewEvent) CloseHandle(j->reviewEvent);
    if (j->turn) CloseHandle(j->turn);
    if (j->thread) CloseHandle(j->thread);
    if (j->log!=INVALID_HANDLE_VALUE) CloseHandle(j->log);
    if (j->destinationPin!=INVALID_HANDLE_VALUE) CloseHandle(j->destinationPin);
    delete j->manifest; delete j->extras; delete j->failureIndex; FreeFailures(j->failures); Release(j->batch);
    for (auto left=j->leftovers;left;) { auto next=left->next; Release(left); left=next; }
    Release(j->sourceLabel); Release(j->destinationLabel);
    Release(j->bufferA); Release(j->bufferB); Release(j);
}
bool AddTask(Job* j,const wchar_t* src,const wchar_t* dst) {
    auto t=static_cast<Task*>(Allocate(sizeof(Task)));
    if (!t) return false;
    t->source=Duplicate(src); t->destination=Duplicate(dst);
    if (!t->source || !t->destination) { Release(t->source); Release(t->destination); Release(t); return false; }
    (j->last ? j->last->next : j->first)=t; j->last=t; return true;
}
bool Continue(Job* j) {
    if (InterlockedCompareExchange(&j->canceled,0,0)) return false;
    DWORD paused=GetTickCount();
    while (WaitForSingleObject(j->pauseEvent,100)!=WAIT_OBJECT_0) {
        if (InterlockedCompareExchange(&j->canceled,0,0)) { j->pausedMilliseconds+=GetTickCount()-paused; return false; }
    }
    j->pausedMilliseconds+=GetTickCount()-paused;
    return !InterlockedCompareExchange(&j->canceled,0,0);
}
DWORD UpdateInterval=120;
void Notify(Job* j,bool finished) {
    if (!j->window) return;
    DWORD now=GetTickCount();
    if (!finished && now-j->lastUpdate<UpdateInterval) return;
    j->lastUpdate=now;
    auto u=static_cast<JobUpdate*>(Allocate(sizeof(JobUpdate)));
    if (!u) return;
    u->jobId=j->id; u->completedBytes=SaturatingSizeAdd(j->completedBytes,j->partBytes); u->skippedBytes=j->skippedBytes;
    u->activeMilliseconds=j->copyStarted ? GetTickCount()-j->copyStarted-j->pausedMilliseconds : 0;
    u->copied=j->copied; u->skipped=j->skipped; u->errors=j->errors; u->directories=j->directories;
    u->percent=j->currentSize ? RatioPixels(j->currentDone,j->currentSize,100) : 0;
    if (u->percent>100) u->percent=100;
    u->finished=finished; u->canceled=j->canceled!=0; u->logFailed=j->logFailed;
    u->scanning=j->scanning; u->plannedFiles=j->plannedFiles; u->plannedBytes=j->plannedBytes; u->collisions=j->collisions;
    CopyText(u->current,1024,j->current);
    if (!PostMessageW(j->window,WM_JOB_UPDATE,0,reinterpret_cast<LPARAM>(u))) Release(u);
}
static bool WriteUtf8(HANDLE h,const wchar_t* text) {
    int size=WideCharToMultiByte(CP_UTF8,0,text,-1,nullptr,0,nullptr,nullptr);
    if (size<=0) return false;
    auto bytes=static_cast<char*>(Allocate(static_cast<SIZE_T>(size)));
    if (!bytes) return false;
    WideCharToMultiByte(CP_UTF8,0,text,-1,bytes,size,nullptr,nullptr);
    DWORD wrote=0; bool ok=WriteFile(h,bytes,static_cast<DWORD>(size-1),&wrote,nullptr) && wrote==static_cast<DWORD>(size-1);
    Release(bytes); return ok;
}
void Log(Job* j,const wchar_t* action,const wchar_t* path,DWORD error) {
    if (j->log==INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t prefix[160], number[32];
    wsprintfW(prefix,L"%04u-%02u-%02u %02u:%02u:%02u\t",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);
    bool ok=WriteUtf8(j->log,prefix) && WriteUtf8(j->log,action) && WriteUtf8(j->log,L"\t") && WriteUtf8(j->log,path);
    if (error) {
        Number(number,32,error); wchar_t message[512]={}; ErrorText(error,message,512);
        ok=ok && WriteUtf8(j->log,L"\t") && WriteUtf8(j->log,number) && WriteUtf8(j->log,L"\t") && WriteUtf8(j->log,message);
    }
    if (!WriteUtf8(j->log,L"\r\n") || !ok) j->logFailed=true;
}
bool OpenJobLog(Job* j) {
    auto folder=static_cast<wchar_t*>(Allocate(PATH_LIMIT*sizeof(wchar_t)));
    if (!folder) return false;
    // %LOCALAPPDATA%\Fixmere\Logs, as Network Rescue uses: the packed app itself runs from a temp cache.
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",folder,PATH_LIMIT);
    wchar_t* logs=nullptr;
    if (n && n<PATH_LIMIT) { auto fixmere=Join(folder,L"Fixmere"); if (fixmere && (CreateDirectoryW(fixmere,nullptr) || GetLastError()==ERROR_ALREADY_EXISTS)) logs=Join(fixmere,L"Logs"); Release(fixmere); }
    else {
        n=GetModuleFileNameW(nullptr,folder,PATH_LIMIT);
        if (!n || n>=PATH_LIMIT) { Release(folder); return false; }
        wchar_t* end=folder+n; while (end>folder && end[-1]!=L'\\') --end; *end=0;
        logs=Join(folder,L"Fixmere Logs");
    }
    Release(folder);
    if (!logs) return false;
    if (!CreateDirectoryW(logs,nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) { Release(logs); return false; }
    SYSTEMTIME st; GetLocalTime(&st); wchar_t name[120];
    wsprintfW(name,L"transfer-%04u%02u%02u-%02u%02u%02u-%lu-%lu.tsv",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond,GetCurrentProcessId(),static_cast<unsigned long>(j->id)); // two transfers added in one moment need two names
    wchar_t* path=Join(logs,name); Release(logs);
    if (!path) return false;
    j->log=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (j->log!=INVALID_HANDLE_VALUE) CopyText(j->logPath,PATH_LIMIT,path);
    Release(path);
    if (j->log==INVALID_HANDLE_VALUE) return false;
    return WriteUtf8(j->log,L"Fixmere Files " FIXMERE_VERSION_TEXT L"\r\nTime\tAction\tPath\tWindows error\tDetails\r\n");
}
void FreeFailures(FailedItem* first) {
    while (first) { auto next=first->next; Release(first->source); Release(first->destination); Release(first); first=next; }
}
unsigned CountFailures(const FailedItem* first) { unsigned count=0; for (;first;first=first->next) ++count; return count; }
constexpr size_t MaxFailures=50000;
// Takes the item. False when it is new and there is no room for it.
static bool AddFailure(FailedItem*& first,FailedItem* item,FailureIndex& index) {
    try {
        const auto known=index.items.find(item);
        if (known!=index.items.end()) { (*known)->error=item->error; (*known)->fromMove=(*known)->fromMove || item->fromMove; FreeFailures(item); return true; }
        if (index.items.size()<MaxFailures) { index.items.insert(item); item->next=first; first=item; return true; }
    } catch (...) {} // out of memory
    FreeFailures(item); return false;
}
bool MergeFailures(FailedItem*& first,FailedItem*& incoming) {
    bool complete=true; FailureIndex index;
    try { for (auto at=first;at;at=at->next) index.items.insert(at); }
    catch (...) { FreeFailures(incoming); incoming=nullptr; return false; }
    while (incoming) { auto item=incoming; incoming=incoming->next; item->next=nullptr; if (!AddFailure(first,item,index)) complete=false; }
    return complete;
}
// The drive or share a path is on, with its last backslash. Text only: it must also work when the drive is gone.
static wchar_t* RootOf(const wchar_t* path) {
    const bool prefix=wcsncmp(path,L"\\\\?\\",4)==0; unsigned at=prefix ? 4 : 0,parts=1;
    if (prefix && !_wcsnicmp(path+4,L"UNC\\",4)) { at=8; parts=2; }
    else if (!prefix && path[0]==L'\\' && path[1]==L'\\') { at=2; parts=2; }
    else if (path[at] && path[at+1]!=L':' && _wcsnicmp(path+at,L"Volume{",7)) return nullptr;
    for (;parts;++at) { if (!path[at]) return nullptr; if (path[at]==L'\\') --parts; }
    auto root=static_cast<wchar_t*>(Allocate((at+1)*sizeof(wchar_t))); if (root) lstrcpynW(root,path,static_cast<int>(at+1)); return root;
}
static bool OpensRoot(const wchar_t* root) {
    HANDLE h=CreateFileW(root,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if (h!=INVALID_HANDLE_VALUE) { CloseHandle(h); return true; }
    const DWORD error=GetLastError(); return error==ERROR_ACCESS_DENIED || error==ERROR_SHARING_VIOLATION; // it is there
}
bool (*RootOpens)(const wchar_t*)=OpensRoot;
// Asked twice, half a second apart: a short interruption is not a lost drive.
static bool RootGone(const wchar_t* path) {
    auto root=RootOf(path); bool gone=root && !RootOpens(root);
    if (gone) { Sleep(500); gone=!RootOpens(root); }
    Release(root); return gone;
}
static void Fail(Job* j,const wchar_t* path,DWORD error) {
    ManifestSet(j,j->failureSource,j->failureDestination,ManifestState::Failed);
    ++j->errors; j->lastFailure=error; Log(j,L"ERROR",path,error);
    if (j->retryAllowed && !j->committed && j->failureSource && j->failureDestination &&
        error!=ERROR_NOT_SUPPORTED && error!=ERROR_INVALID_PARAMETER && error!=ERROR_DIRECTORY) {
        Log(j,L"RETRY_SOURCE",j->failureSource);
        Log(j,L"RETRY_DESTINATION",j->failureDestination);
        auto item=static_cast<FailedItem*>(Allocate(sizeof(FailedItem)));
        if (item) {
            item->source=Duplicate(j->failureSource); item->destination=Duplicate(j->failureDestination); item->error=error;item->fromMove=j->moving||j->recoveryCopy;
            if (!item->source || !item->destination) { FreeFailures(item); item=nullptr; }
        }
        if (item && !j->failureIndex) { try { j->failureIndex=new FailureIndex; } catch (...) { FreeFailures(item); item=nullptr; } }
        if (!item || !AddFailure(j->failures,item,*j->failureIndex)) j->queueIncomplete=true;
    }
    // Nothing more can succeed once the drive or share itself is gone. The window calls this "disconnected storage".
    if (!j->storageDisconnected && j->failureSource && j->failureDestination && error!=ERROR_ACCESS_DENIED && error!=ERROR_SHARING_VIOLATION && error!=ERROR_STREAMS_NOT_KEPT) {
        const auto lost=RootGone(j->failureDestination) ? j->failureDestination : RootGone(j->failureSource) ? j->failureSource : nullptr;
        if (lost) { Log(j,L"STORAGE_LOST",lost); j->storageDisconnected=true; InterlockedExchange(&j->canceled,1); }
    }
    Notify(j);
}
static bool SameNameCharacter(wchar_t a,wchar_t b) { return CompareStringOrdinal(&a,1,&b,1,TRUE)==CSTR_EQUAL; }
// Category filter: with no filter every file is included.
static bool Included(const Job* j,const wchar_t* path) { return !j->filter || NameMatches(Leaf(path),j->filter,true,SameNameCharacter); }
static UINT VolumeType(const wchar_t* path,wchar_t* fileSystem,DWORD capacity) {
    auto volume=static_cast<wchar_t*>(Allocate(PATH_LIMIT*sizeof(wchar_t))); UINT type=DRIVE_UNKNOWN;
    if (volume && GetVolumePathNameW(path,volume,PATH_LIMIT)) { type=GetDriveTypeW(volume); if (fileSystem && !GetVolumeInformationW(volume,nullptr,0,nullptr,nullptr,nullptr,fileSystem,capacity)) *fileSystem=0; }
    Release(volume); return type;
}
// FAT and FAT32 cannot hold a file of 4 GiB or more; exFAT and NTFS can.
static bool TooLargeForTarget(const wchar_t* destination,ULONGLONG size) {
    if (size<=0xFFFFFFFFull) return false;
    wchar_t fileSystem[16]={}; VolumeType(destination,fileSystem,16); return Equal(fileSystem,L"FAT") || Equal(fileSystem,L"FAT32");
}
static bool SameIdentity(HANDLE a,HANDLE b) {
    BY_HANDLE_FILE_INFORMATION x={},y={};
    return GetFileInformationByHandle(a,&x) && GetFileInformationByHandle(b,&y) &&
        x.dwVolumeSerialNumber==y.dwVolumeSerialNumber && x.nFileIndexHigh==y.nFileIndexHigh && x.nFileIndexLow==y.nFileIndexLow;
}
static bool ResolveConflict(Job* j,const wchar_t* source,const wchar_t* destination) {
    if (!j->askOnConflict) return true;
    if (!j->window) { SetLastError(ERROR_INVALID_WINDOW_HANDLE); return false; }
    auto request=static_cast<ConflictRequest*>(Allocate(sizeof(ConflictRequest)));
    if (!request) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    CopyText(j->current,1024,Leaf(source)); j->lastUpdate=0; Notify(j); const DWORD asked=GetTickCount(); // the card behind the question is up to date
    request->answered=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    request->source=source; request->destination=destination; request->choice=ConflictChoice::Cancel;
    if (!request->answered || !PostMessageW(j->window,WM_JOB_CONFLICT,j->id,reinterpret_cast<LPARAM>(request))) {
        DWORD error=GetLastError(); if (request->answered) CloseHandle(request->answered); Release(request); SetLastError(error); return false;
    }
    // The UI owns the pending message until it signals. Do not free the request
    // early on cancellation: a queued UI message would otherwise reference it.
    DWORD waited=WaitForSingleObject(request->answered,INFINITE);
    if (j->copyStarted) j->pausedMilliseconds+=GetTickCount()-asked; // waiting for an answer is not copying
    ConflictChoice choice=request->choice;
    CloseHandle(request->answered); Release(request);
    if (waited!=WAIT_OBJECT_0) { SetLastError(ERROR_INVALID_HANDLE); return false; }
    if (InterlockedCompareExchange(&j->canceled,0,0)) { SetLastError(ERROR_REQUEST_ABORTED); return false; }
    j->askOnConflict=false; j->conflictChoice=choice; j->replace=choice==ConflictChoice::OverwriteAll;
    if (choice==ConflictChoice::Cancel) { InterlockedExchange(&j->canceled,1); SetLastError(ERROR_REQUEST_ABORTED); return false; }
    Log(j,choice==ConflictChoice::OverwriteAll ? L"POLICY_OVERWRITE_ALL" : choice==ConflictChoice::KeepBoth ? L"POLICY_KEEP_BOTH" : choice==ConflictChoice::UpdateNewer ? L"POLICY_NEWER_ONLY" : choice==ConflictChoice::RenameOld ? L"POLICY_KEEP_OLD" : L"POLICY_SKIP_ALL",destination);
    return true;
}
static wchar_t* UniqueTarget(const wchar_t* destination) {
    unsigned length=Length(destination);
    if (length+24>=PATH_LIMIT) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return nullptr; }
    const wchar_t* name=Leaf(destination); unsigned extension=length;
    for (const wchar_t* p=name+1;*p;++p) if (*p==L'.') extension=static_cast<unsigned>(p-destination);
    auto result=static_cast<wchar_t*>(Allocate((length+24)*sizeof(wchar_t)));
    if (!result) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return nullptr; }
    auto volume=static_cast<wchar_t*>(Allocate(PATH_LIMIT*sizeof(wchar_t)));DWORD component=0;
    bool known=volume && GetVolumePathNameW(destination,volume,PATH_LIMIT) && GetVolumeInformationW(volume,nullptr,0,nullptr,&component,nullptr,nullptr,0);
    DWORD volumeError=GetLastError();Release(volume);
    if(!known || component<8){Release(result);SetLastError(known?ERROR_FILENAME_EXCED_RANGE:volumeError);return nullptr;}
    unsigned prefix=static_cast<unsigned>(name-destination),extLength=length-extension;
    for (unsigned number=1;number<=9999;++number) {
        wchar_t suffix[24]; wsprintfW(suffix,L" (%u)",number);unsigned suffixLength=Length(suffix);
        unsigned keepExt=extLength<component-suffixLength-1?extLength:component-suffixLength-1;
        unsigned base=extension-prefix;if(base>component-suffixLength-keepExt)base=component-suffixLength-keepExt;
        if(base && name[base-1]>=0xd800 && name[base-1]<=0xdbff)--base;
        lstrcpynW(result,destination,static_cast<int>(prefix+base+1));lstrcatW(result,suffix);
        unsigned end=Length(result);CopyText(result+end,keepExt+1,destination+extension);
        DWORD attributes=GetFileAttributesW(result),error=GetLastError();
        if (attributes==INVALID_FILE_ATTRIBUTES && error==ERROR_FILE_NOT_FOUND) return result;
        if (attributes==INVALID_FILE_ATTRIBUTES) { Release(result); SetLastError(error); return nullptr; }
    }
    Release(result); SetLastError(ERROR_FILE_EXISTS); return nullptr;
}
// Small-file workers wait while the job is paused and stop on cancel, without touching the job's counters.
static bool Running(Job* j) {
    while (WaitForSingleObject(j->pauseEvent,100)!=WAIT_OBJECT_0) if (InterlockedCompareExchange(&j->canceled,0,0)) return false;
    return !InterlockedCompareExchange(&j->canceled,0,0);
}
// written: the destination was just written, so read it from the drive itself. Windows' own copy in memory would hide a bad write.
static bool SameContent(Job* j,const wchar_t* source,const wchar_t* destination,BYTE* bufferA,BYTE* bufferB,bool worker,bool written) {
    HANDLE a=CreateFileW(source,GENERIC_READ,FILE_SHARE_READ|(j->moving ? FILE_SHARE_DELETE : 0),nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if (a==INVALID_HANDLE_VALUE) return false;
    auto open=[&](bool direct) { return CreateFileW(destination,GENERIC_READ,FILE_SHARE_READ|(j->moving ? FILE_SHARE_DELETE : 0),nullptr,OPEN_EXISTING,(direct ? FILE_FLAG_NO_BUFFERING : FILE_FLAG_SEQUENTIAL_SCAN)|FILE_FLAG_OPEN_REPARSE_POINT,nullptr); };
    HANDLE b=open(written);
    if (b==INVALID_HANDLE_VALUE && written && GetLastError()==ERROR_INVALID_PARAMETER) { written=false; b=open(false); } // a file system without direct reads
    if (written) bufferB+=DISK_ALIGNMENT-reinterpret_cast<ULONG_PTR>(bufferB)%DISK_ALIGNMENT;
    if (b==INVALID_HANDLE_VALUE) { DWORD e=GetLastError(); CloseHandle(a); SetLastError(e); return false; }
    bool good=true; DWORD error=ERROR_CRC; LARGE_INTEGER sa={},sb={};
    if (!GetFileSizeEx(a,&sa) || !GetFileSizeEx(b,&sb)) { good=false; error=GetLastError(); }
    else if (sa.QuadPart!=sb.QuadPart) good=false;
    if (!worker) { j->currentDone=0; j->currentSize=static_cast<ULONGLONG>(sa.QuadPart); } // the check has its own bar
    for (LONGLONG left=good ? sa.QuadPart : 0;left;) {
        if (!(worker ? Running(j) : Continue(j))) { good=false; error=ERROR_REQUEST_ABORTED; break; }
        DWORD na=0,nb=0;
        if (!ReadFile(a,bufferA,BUFFER_SIZE,&na,nullptr)) { good=false; error=GetLastError(); break; }
        BOOL read=ReadFile(b,bufferB,BUFFER_SIZE,&nb,nullptr);
        if (!read && written && left==sa.QuadPart && GetLastError()==ERROR_INVALID_PARAMETER) {
            CloseHandle(b); written=false; b=open(false); read=b!=INVALID_HANDLE_VALUE && ReadFile(b,bufferB,BUFFER_SIZE,&nb,nullptr);
        }
        if (!read) { good=false; error=GetLastError(); break; }
        if (na!=nb || !na) { good=false; break; }
        if (memcmp(bufferA,bufferB,na)) { good=false; break; }
        left-=na;
        if (!worker) { j->currentDone+=na; j->comparedBytes+=na; Notify(j); }
    }
    if (b!=INVALID_HANDLE_VALUE) CloseHandle(b);
    CloseHandle(a); if (!good) SetLastError(error); return good;
}
bool CompareFiles(Job* j,const wchar_t* source,const wchar_t* destination) { return SameContent(j,source,destination,j->bufferA,j->bufferB,false,false); }
// Only a clear answer from Windows counts as "cannot": when in doubt every stream must arrive.
static bool VolumeKeepsStreams(const wchar_t* path) {
    auto volume=static_cast<wchar_t*>(Allocate(PATH_LIMIT*sizeof(wchar_t))); DWORD flags=0;
    const bool cannot=volume && GetVolumePathNameW(path,volume,PATH_LIMIT) &&
        GetVolumeInformationW(volume,nullptr,0,nullptr,nullptr,&flags,nullptr,0) && !(flags&FILE_NAMED_STREAMS);
    Release(volume); return !cannot;
}
bool (*TargetKeepsStreams)(const wchar_t*)=VolumeKeepsStreams;
enum LostData : unsigned { LostZone=1,LostExtra=2 };
// lost: what a target without named streams cannot store: the "downloaded" mark, and in a copy other extra data. A move refuses that.
static bool VerifyStreams(Job* j,const wchar_t* source,const wchar_t* target,unsigned& lost,BYTE* bufferA=nullptr,BYTE* bufferB=nullptr) {
    const bool worker=bufferA!=nullptr; if (!worker) { bufferA=j->bufferA; bufferB=j->bufferB; }
    if (!SameContent(j,source,target,bufferA,bufferB,worker,true)) return false;
    WIN32_FIND_STREAM_DATA data={};
    HANDLE streams=FindFirstStreamW(source,FindStreamInfoStandard,&data,0);
    if (streams==INVALID_HANDLE_VALUE) {
        DWORD e=GetLastError();
        if (e==ERROR_HANDLE_EOF) return true;
        // A filesystem without named streams has only the primary stream.
        if (!VolumeKeepsStreams(source)) return true;
        SetLastError(e); return false;
    }
    bool ok=true,asked=false,keeps=true;
    do {
        if (Equal(data.cStreamName,L"::$DATA")) continue;
        if (!asked) { keeps=TargetKeepsStreams(target); asked=true; }
        if (!keeps) {
            if (Equal(data.cStreamName,L":Zone.Identifier:$DATA")) { lost|=LostZone; continue; }
            if (!j->moving) { lost|=LostExtra; continue; } // the original stays
            SetLastError(ERROR_STREAMS_NOT_KEPT); ok=false; break;
        }
        unsigned a=Length(source),b=Length(target),n=Length(data.cStreamName);
        if (a+n>=PATH_LIMIT || b+n>=PATH_LIMIT) { SetLastError(ERROR_FILENAME_EXCED_RANGE); ok=false; break; }
        auto s=static_cast<wchar_t*>(Allocate((a+n+1)*sizeof(wchar_t)));
        auto t=static_cast<wchar_t*>(Allocate((b+n+1)*sizeof(wchar_t)));
        if (!s || !t) { Release(s); Release(t); SetLastError(ERROR_NOT_ENOUGH_MEMORY); ok=false; break; }
        CopyText(s,a+n+1,source); lstrcatW(s,data.cStreamName);
        CopyText(t,b+n+1,target); lstrcatW(t,data.cStreamName);
        ok=SameContent(j,s,t,bufferA,bufferB,worker,true); DWORD e=GetLastError(); Release(s); Release(t); SetLastError(e);
        if (!ok) break;
    } while (FindNextStreamW(streams,&data));
    DWORD e=GetLastError();
    if (ok && e!=ERROR_HANDLE_EOF) ok=false;
    FindClose(streams); if (!ok) SetLastError(e); return ok;
}
static DWORD CALLBACK CopyProgress(LARGE_INTEGER total,LARGE_INTEGER transferred,LARGE_INTEGER,LARGE_INTEGER,DWORD,DWORD,HANDLE,HANDLE,LPVOID context) {
    auto j=static_cast<Job*>(context);
    j->currentDone=static_cast<ULONGLONG>(transferred.QuadPart); j->currentSize=static_cast<ULONGLONG>(total.QuadPart); j->partBytes=j->currentDone;
    if (j->testCancelOnProgress && transferred.QuadPart>0) InterlockedExchange(&j->canceled,1);
    Notify(j); return Continue(j) ? PROGRESS_CONTINUE : PROGRESS_CANCEL;
}
static bool DeleteTemporary(const wchar_t* path) {
    DWORD attr=GetFileAttributesW(path);
    if (attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(path,attr&~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
    if (DeleteFileW(path)) return true;
    return GetLastError()==ERROR_FILE_NOT_FOUND;
}
static void RemoveTemporary(Job* j,const wchar_t* path) {
    if (DeleteTemporary(path)) return;
    const unsigned length=Length(path); auto left=static_cast<Leftover*>(Allocate(sizeof(Leftover)+length*sizeof(wchar_t)));
    if (!left) return;
    CopyText(left->path,length+1,path);
    // Workers add here too; nobody takes anything out before they have ended.
    do left->next=j->leftovers; while (InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(&j->leftovers),left,left->next)!=left->next);
}
// The share or drive may be back by now. What stays is named in the log.
static void RemoveLeftovers(Job* j) {
    if (!j->leftovers) return;
    const bool reachable=!RootGone(j->leftovers->path);
    for (auto left=j->leftovers;left;left=left->next)
        if (!reachable || !DeleteTemporary(left->path)) Log(j,L"TEMPORARY_FILE_LEFT",left->path,reachable ? GetLastError() : ERROR_NOT_READY);
}
// Everything written on a volume reaches the drive in one call. Needs administrator rights and one of Windows' own file systems;
// a network folder has no such call. ask: only whether it can be done.
static bool FlushWholeVolume(const wchar_t* volume,bool ask) {
    HANDLE h=CreateFileW(volume,GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    bool ok; wchar_t fileSystem[16]={};
    if (ask) { VolumeType(volume,fileSystem,16); ok=Equal(fileSystem,L"NTFS") || Equal(fileSystem,L"ReFS") || Equal(fileSystem,L"FAT32") || Equal(fileSystem,L"exFAT") || Equal(fileSystem,L"FAT"); }
    else ok=FlushFileBuffers(h)!=FALSE;
    const DWORD error=GetLastError(); CloseHandle(h); SetLastError(error); return ok;
}
constexpr ULONGLONG ConfirmTogetherFrom=300; // files. Confirming a whole volume took about as long as confirming this many one by one.
bool (*ConfirmVolume)(const wchar_t*,bool)=FlushWholeVolume;
// Hands the file's data to the drive and reports a failed write, without waiting for the drive to empty its own memory.
// Windows 7 and some file systems cannot: there the file is confirmed completely.
static bool WriteOut(HANDLE file) {
    struct { union { LONG status; void* pointer; }; ULONG_PTR information; } result={};
    using Flush=LONG(NTAPI*)(HANDLE,ULONG,void*,ULONG,void*); using ToError=ULONG(NTAPI*)(LONG);
    static const HMODULE ntdll=GetModuleHandleW(L"ntdll.dll");
    static const auto flush=reinterpret_cast<Flush>(reinterpret_cast<ULONG_PTR>(GetProcAddress(ntdll,"NtFlushBuffersFileEx")));
    static const auto toError=reinterpret_cast<ToError>(reinterpret_cast<ULONG_PTR>(GetProcAddress(ntdll,"RtlNtStatusToDosError")));
    if (!flush || !toError) return FlushFileBuffers(file)!=FALSE;
    const LONG status=flush(file,1,nullptr,0,&result); // FLUSH_FLAGS_FILE_DATA_ONLY
    if (status>=0) return true;
    const DWORD error=toError(status);
    if (error==ERROR_INVALID_PARAMETER || error==ERROR_NOT_SUPPORTED || error==ERROR_INVALID_FUNCTION) return FlushFileBuffers(file)!=FALSE;
    SetLastError(error); return false;
}
// each: this file alone is confirmed on the drive now. Otherwise its volume is, once, before the job is reported as finished.
static bool SaveData(Job* j,const wchar_t* path,bool each) {
    HANDLE file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    if (each) InterlockedIncrement(&j->fileConfirmations);
    const bool ok=each ? FlushFileBuffers(file)!=FALSE : WriteOut(file);
    const DWORD error=GetLastError(); CloseHandle(file); SetLastError(error); return ok;
}
static bool SameFileInfo(const BY_HANDLE_FILE_INFORMATION& a,const BY_HANDLE_FILE_INFORMATION& b) {
    return a.dwVolumeSerialNumber==b.dwVolumeSerialNumber && a.nFileIndexHigh==b.nFileIndexHigh && a.nFileIndexLow==b.nFileIndexLow &&
        a.nFileSizeHigh==b.nFileSizeHigh && a.nFileSizeLow==b.nFileSizeLow && CompareFileTime(&a.ftLastWriteTime,&b.ftLastWriteTime)==0;
}
void (*AfterCommit)(const wchar_t*)=nullptr;
bool HoldCheckedCopy=true;
static bool RenameOpened(HANDLE file,const wchar_t* dst,bool replace) {
    SIZE_T bytes=Length(dst)*sizeof(wchar_t);
    auto rename=static_cast<FILE_RENAME_INFO*>(Allocate(sizeof(FILE_RENAME_INFO)+bytes));
    if (!rename) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    rename->ReplaceIfExists=replace; rename->RootDirectory=nullptr; rename->FileNameLength=static_cast<DWORD>(bytes); memcpy(rename->FileName,dst,bytes);
    const bool ok=SetFileInformationByHandle(file,FileRenameInfo,rename,static_cast<DWORD>(sizeof(FILE_RENAME_INFO)+bytes))!=FALSE;
    const DWORD error=GetLastError(); Release(rename); SetLastError(error); return ok;
}
// held: the copy stayed open for this job alone since before its check, so nobody can have changed it. Otherwise it is read again.
static bool RemoveMovedSource(Job* j,const wchar_t* src,const wchar_t* dst,const BY_HANDLE_FILE_INFORMATION& original,bool directory,bool held=false) {
    if (!Continue(j)) return false;
    HANDLE guard=CreateFileW(src,GENERIC_READ|DELETE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    BY_HANDLE_FILE_INFORMATION current={};
    if (guard==INVALID_HANDLE_VALUE) return false;
    if (!OpenedInfo(guard,&current)) { DWORD error=GetLastError(); CloseHandle(guard); SetLastError(error); return false; }
    bool ok=!(current.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && SameFileInfo(original,current);
    if (!ok) { CloseHandle(guard); SetLastError(ERROR_FILE_INVALID); return false; }
    HANDLE target=directory || held ? INVALID_HANDLE_VALUE : CreateFileW(dst,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    unsigned lost=0; // counted when the copy was committed
    if (!directory && !held) ok=target!=INVALID_HANDLE_VALUE && VerifyStreams(j,src,dst,lost);
    if (ok && Continue(j)) ok=DeleteOpened(guard);
    else ok=false;
    DWORD error=GetLastError();
    if (target!=INVALID_HANDLE_VALUE) CloseHandle(target);
    CloseHandle(guard);
    if (ok) { if (!directory) ++j->moved; Log(j,L"MOVE_SOURCE_REMOVED",src); }
    else SetLastError(error ? error : ERROR_REQUEST_ABORTED);
    return ok;
}
static void CountLost(Job* j,unsigned lost,const wchar_t* path) {
    if (lost&LostZone) { ++j->zoneLost; Log(j,L"DOWNLOAD_MARK_NOT_KEPT",path); }
    if (lost&LostExtra) { ++j->extraDataLost; Log(j,L"EXTRA_DATA_NOT_KEPT",path); }
}
bool ReadOpenFiles=true;
// How a file is read that Windows does not hand to its own copy function.
struct SourceFile { std::wstring path; bool special=false,inUse=false,snapshot=false; std::vector<std::wstring> streams; };
static HANDLE OpenSnapshot(Job* j,const wchar_t* src,SourceFile& file) {
    auto extras=ReadOpenFiles ? Extras(j) : nullptr; if (!extras) return INVALID_HANDLE_VALUE;
    CopyText(j->current,1024,L"Reading a locked file from a snapshot: "); lstrcpynW(j->current+39,Leaf(src),985); j->lastUpdate=0; Notify(j);
    const auto path=extras->shadows.path(src,[j] { return Continue(j); });
    HANDLE h=path.empty() ? INVALID_HANDLE_VALUE : CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if (h!=INVALID_HANDLE_VALUE) { file.path=path; file.special=file.snapshot=true; file.inUse=false; }
    return h;
}
static HANDLE OpenSource(Job* j,const wchar_t* src,SourceFile& file) {
    HANDLE h=CreateFileW(src,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    DWORD error=GetLastError(); file.path=src;
    if (h!=INVALID_HANDLE_VALUE || j->moving) return h;
    const auto open=[&](DWORD share) { h=CreateFileW(src,GENERIC_READ,share,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_BACKUP_SEMANTICS,nullptr); if (h==INVALID_HANDLE_VALUE) error=GetLastError(); return h!=INVALID_HANDLE_VALUE; };
    if (error==ERROR_ACCESS_DENIED && open(FILE_SHARE_READ)) { file.special=true; return h; }
    if (error==ERROR_SHARING_VIOLATION && ReadOpenFiles && open(copy_everything::ShareAll)) { file.special=file.inUse=true; return h; }
    if (error==ERROR_SHARING_VIOLATION) h=OpenSnapshot(j,src,file);
    if (h==INVALID_HANDLE_VALUE) SetLastError(error);
    return h;
}
// The data and the extra streams of an opened file. A file that grows meanwhile is copied up to the size it had.
static bool CopyOpened(Job* j,HANDLE source,SourceFile& file,const wchar_t* temp,unsigned& lost) {
    const auto copy=[&](HANDLE in,const std::wstring& to,bool main) {
        HANDLE out=CreateFileW(to.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr); if (out==INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER total={},done={}; bool ok=GetFileSizeEx(in,&total)!=FALSE;
        while (ok && done.QuadPart<total.QuadPart) {
            const LONGLONG left=total.QuadPart-done.QuadPart; DWORD got=0,put=0;
            ok=ReadFile(in,j->bufferA,left<BUFFER_SIZE ? static_cast<DWORD>(left) : BUFFER_SIZE,&got,nullptr)!=FALSE;
            if (ok && !got) break; // it became shorter
            ok=ok && WriteFile(out,j->bufferA,got,&put,nullptr) && put==got; done.QuadPart+=got;
            if (ok && main) ok=CopyProgress(total,done,{},{},0,0,nullptr,nullptr,j)==PROGRESS_CONTINUE;
            if (!ok && j->canceled) SetLastError(ERROR_REQUEST_ABORTED);
        }
        const DWORD error=GetLastError(); CloseHandle(out); SetLastError(error); return ok;
    };
    if (!copy(source,temp,true)) return false;
    file.streams.clear(); std::vector<ULONGLONG> room(8192);
    if (!GetFileInformationByHandleEx(source,FileStreamInfo,room.data(),static_cast<DWORD>(room.size()*sizeof(room[0])))) {
        const DWORD error=GetLastError(); if (error==ERROR_HANDLE_EOF || !VolumeKeepsStreams(file.path.c_str())) return true;
        SetLastError(error); return false;
    }
    const bool keeps=TargetKeepsStreams(temp);
    for (auto at=reinterpret_cast<const BYTE*>(room.data());;) {
        const auto one=reinterpret_cast<const FILE_STREAM_INFO*>(at); const std::wstring name(one->StreamName,one->StreamNameLength/sizeof(wchar_t));
        if (name!=L"::$DATA" && !name.empty()) {
            if (!keeps) lost|=name==L":Zone.Identifier:$DATA" ? LostZone : LostExtra;
            else {
                HANDLE in=CreateFileW((file.path+name).c_str(),GENERIC_READ,copy_everything::ShareAll,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr); if (in==INVALID_HANDLE_VALUE) return false;
                const bool ok=copy(in,temp+name,false); const DWORD error=GetLastError(); CloseHandle(in); SetLastError(error); if (!ok) return false;
                file.streams.push_back(name);
            }
        }
        if (!one->NextEntryOffset) return true;
        at+=one->NextEntryOffset;
    }
}
static bool VerifyOpened(Job* j,const SourceFile& file,const std::wstring& temp) {
    if (!SameContent(j,file.path.c_str(),temp.c_str(),j->bufferA,j->bufferB,false,true)) return false;
    for (const auto& name:file.streams) if (!SameContent(j,(file.path+name).c_str(),(temp+name).c_str(),j->bufferA,j->bufferB,false,true)) return false;
    return true;
}
static bool CopyOneFile(Job* j,const wchar_t* src,const wchar_t* dst) {
    wchar_t* unique=nullptr; bool replace=j->replace;
    // "Rename existing to .old": the original's new name, so any failure before the commit can give it its name back.
    wchar_t* renamedOld=nullptr;
    // A rename-back that fails (another program created the name meanwhile) is logged with the backup's path, never overwritten.
    auto restoreOld=[&]{ if (!renamedOld) return; if (MoveFileExW(renamedOld,dst,MOVEFILE_WRITE_THROUGH)) Log(j,L"EXISTING_RESTORED",dst); else Log(j,L"EXISTING_KEPT_AS_OLD",renamedOld); Release(renamedOld); renamedOld=nullptr; };
    SourceFile file; HANDLE pin=OpenSource(j,src,file);
    if (pin==INVALID_HANDLE_VALUE) { const DWORD error=GetLastError(); if (j->canceled) Log(j,L"CANCELED",src); else Fail(j,src,error); return false; }
    BY_HANDLE_FILE_INFORMATION info={};
    if (!OpenedInfo(pin,&info) || (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_ENCRYPTED))) {
        CloseHandle(pin); Fail(j,src,ERROR_NOT_SUPPORTED); return false;
    }
    ManifestNow(j,src,dst,info,info.nNumberOfLinks>1);
    if (TooLargeForTarget(dst,(static_cast<ULONGLONG>(info.nFileSizeHigh)<<32)|info.nFileSizeLow)) { CloseHandle(pin); Fail(j,dst,ERROR_FILE_TOO_LARGE); return false; }
    DWORD dstAttr=PathAttributes(dst);
    if (dstAttr!=INVALID_FILE_ATTRIBUTES) {
        HANDLE dh=CreateFileW(dst,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
        bool same=dh!=INVALID_HANDLE_VALUE && SameIdentity(pin,dh);
        if (dh!=INVALID_HANDLE_VALUE) CloseHandle(dh);
        if (same || (dstAttr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) { CloseHandle(pin); Fail(j,dst,ERROR_INVALID_PARAMETER); return false; }
        if (!ResolveConflict(j,src,dst)) {
            DWORD error=GetLastError(); CloseHandle(pin);
            if (!j->canceled) Fail(j,dst,error);
            return false;
        }
        replace=j->replace;
        if (!replace && j->conflictChoice==ConflictChoice::UpdateNewer) {
            WIN32_FILE_ATTRIBUTE_DATA existing={};
            replace=GetFileAttributesExW(dst,GetFileExInfoStandard,&existing) && folder_compare::newer(info.ftLastWriteTime,existing.ftLastWriteTime)>0;
        }
        if (!replace && j->conflictChoice==ConflictChoice::RenameOld) {
            // Keep the existing file as "name.old" (numbered if that exists too), then copy normally.
            unsigned n=Length(dst); auto old=static_cast<wchar_t*>(Allocate((n+5)*sizeof(wchar_t))); wchar_t* aside=nullptr;
            if (old) { CopyText(old,n+5,dst); lstrcatW(old,L".old"); if (GetFileAttributesW(old)!=INVALID_FILE_ATTRIBUTES) aside=UniqueTarget(old); }
            bool renamed=old && (aside || GetFileAttributesW(old)==INVALID_FILE_ATTRIBUTES) && MoveFileExW(dst,aside ? aside : old,MOVEFILE_WRITE_THROUGH);
            DWORD error=GetLastError();
            if (renamed) { Log(j,L"EXISTING_RENAMED_OLD",aside ? aside : old); renamedOld=Duplicate(aside ? aside : old);
                // Without a copy of the backup's name there is no way back later: put the original back now and stop.
                if (!renamedOld) { MoveFileExW(aside ? aside : old,dst,MOVEFILE_WRITE_THROUGH); Release(old); Release(aside); CloseHandle(pin); Fail(j,dst,ERROR_NOT_ENOUGH_MEMORY); return false; } }
            Release(old); Release(aside);
            if (!renamed) { CloseHandle(pin); Fail(j,dst,error ? error : ERROR_NOT_ENOUGH_MEMORY); return false; }
        } else if (!replace && j->conflictChoice==ConflictChoice::KeepBoth) {
            unique=UniqueTarget(dst);
            if (!unique) { DWORD error=GetLastError(); CloseHandle(pin); Fail(j,dst,error); return false; }
            dst=unique;
        } else if (!replace) {
            j->skippedBytes=SaturatingSizeAdd(j->skippedBytes,(static_cast<ULONGLONG>(info.nFileSizeHigh)<<32)|info.nFileSizeLow);
            ++j->skipped; ManifestSet(j,src,j->failureDestination,ManifestState::Skipped);
            Log(j,L"SKIP_EXISTS",dst);
            // Skip never means the existing data is an adequate backup. Check the
            // primary stream when verification was requested; never overwrite it.
            if (j->verify) {
                const bool matched=CompareFiles(j,src,dst); const DWORD why=GetLastError();
                Log(j,matched ? L"SKIP_PRIMARY_MATCH" : why==ERROR_CRC ? L"SKIP_PRIMARY_DIFFERS" : L"SKIP_PRIMARY_NOT_CHECKED",dst,matched ? 0 : why);
            } else Log(j,L"SKIP_PRIMARY_NOT_CHECKED",dst);
            CloseHandle(pin); return true;
        }
    } else if (GetLastError()!=ERROR_FILE_NOT_FOUND && GetLastError()!=ERROR_PATH_NOT_FOUND) {
        DWORD e=GetLastError(); CloseHandle(pin); Fail(j,dst,e); return false;
    }
    // Place the temporary file beside the target, then commit on the same volume.
    auto parent=Duplicate(dst);
    if (!parent) { CloseHandle(pin); Fail(j,dst,ERROR_NOT_ENOUGH_MEMORY); Release(unique); restoreOld(); return false; }
    wchar_t* leaf=const_cast<wchar_t*>(Leaf(parent)); *leaf=0;
    wchar_t name[128];
    wsprintfW(name,L".fixmere-%lu-%lu-%lu.partial",GetCurrentProcessId(),GetTickCount(),j->copied+j->skipped+j->errors);
    wchar_t* temp=Join(parent,name); Release(parent);
    if (!temp) { CloseHandle(pin); Fail(j,dst,GetLastError()); Release(unique); restoreOld(); return false; }
    CopyText(j->current,1024,Leaf(src)); j->currentDone=0; j->currentSize=0; j->partBytes=0; Notify(j);
    BOOL cancel=FALSE;
    unsigned lost=0;
    const auto copy=[&] { return file.special ? CopyOpened(j,pin,file,temp,lost) : CopyFileExW(src,temp,CopyProgress,j,&cancel,COPY_FILE_FAIL_IF_EXISTS)!=FALSE; };
    bool copied=copy(); DWORD error=GetLastError();
    if (!copied && error==ERROR_LOCK_VIOLATION && !file.snapshot && !j->moving && !j->canceled) { // a program holds a part of it
        RemoveTemporary(j,temp); HANDLE frozen=OpenSnapshot(j,src,file); BY_HANDLE_FILE_INFORMATION then={};
        if (frozen!=INVALID_HANDLE_VALUE && OpenedInfo(frozen,&then)) { CloseHandle(pin); pin=frozen; info=then; lost=0; ManifestNow(j,src,j->failureDestination,info,true); copied=copy(); error=GetLastError(); }
        else if (frozen!=INVALID_HANDLE_VALUE) CloseHandle(frozen);
    }
    WIN32_FILE_ATTRIBUTE_DATA now={};
    if (copied && file.inUse && GetFileAttributesExW(temp,GetFileExInfoStandard,&now)) { info.nFileSizeHigh=now.nFileSizeHigh; info.nFileSizeLow=now.nFileSizeLow; ManifestNow(j,src,j->failureDestination,info,true); } // it may have grown since it was opened
    if (!copied) {
        j->partBytes=0;
        // A collision belongs to somebody else; never remove that file.
        if (error!=ERROR_FILE_EXISTS && error!=ERROR_ALREADY_EXISTS) RemoveTemporary(j,temp);
        if (j->canceled) Log(j,L"CANCELED",src); else Fail(j,src,error);
        Release(temp); Release(unique); CloseHandle(pin); restoreOld(); return false;
    }
    DWORD attributes=GetFileAttributesW(temp);
    bool ready=attributes!=INVALID_FILE_ATTRIBUTES;
    if (ready && file.special) attributes=info.dwFileAttributes&(FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_ARCHIVE|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED);
    else if (ready && (attributes&FILE_ATTRIBUTE_READONLY)) ready=SetFileAttributesW(temp,attributes&~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY))!=FALSE;
    if (file.special && !attributes) attributes=FILE_ATTRIBUTE_NORMAL;
    // Before an original is deleted or an existing file is replaced, the new copy must already be safe on the drive.
    const bool each=!j->confirmAtEnd || j->moving || replace || renamedOld;
    ready=ready && SaveData(j,temp,each);
    // Not shared for writing, renaming or deleting. File numbers and times would not do: FAT32 and exFAT give a swapped file the same ones.
    HANDLE checked=INVALID_HANDLE_VALUE;
    if (ready && j->moving && HoldCheckedCopy) checked=CreateFileW(temp,GENERIC_READ|DELETE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_WRITE_THROUGH,nullptr);
    auto unpin=[&]{ if (checked!=INVALID_HANDLE_VALUE) CloseHandle(checked); checked=INVALID_HANDLE_VALUE; };
    const bool check=(j->verify || j->moving) && !file.inUse; // a file in use may already be different again
    if (ready && check) {
        wchar_t text[1024]=L"Verifying: ";
        lstrcpynW(text+11,Leaf(src),1013); CopyText(j->current,1024,text); Notify(j);
        ready=file.special ? VerifyOpened(j,file,temp) : VerifyStreams(j,src,temp,lost);
    }
    // CopyFileEx preserves last-write time but does not promise creation time.
    // Apply the pinned source metadata before committing the temporary file.
    if (ready) {
        HANDLE metadata=CreateFileW(temp,FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(metadata==INVALID_HANDLE_VALUE) ready=false;
        else { ready=SetFileTime(metadata,&info.ftCreationTime,&info.ftLastAccessTime,&info.ftLastWriteTime)!=FALSE; DWORD metadataError=GetLastError(); CloseHandle(metadata); SetLastError(metadataError); }
    }
    if (ready && !Continue(j)) { ready=false; SetLastError(ERROR_REQUEST_ABORTED); }
    error=GetLastError();
    if (ready) {
        ready=checked!=INVALID_HANDLE_VALUE && RenameOpened(checked,dst,replace);
        // A copy, or a drive or server that cannot rename an open file: let go of it. A move then checks it again.
        if (!ready) { unpin(); ready=MoveFileExW(temp,dst,(each ? MOVEFILE_WRITE_THROUGH : 0)|(replace ? MOVEFILE_REPLACE_EXISTING : 0))!=FALSE; }
        error=GetLastError();
        if (ready && AfterCommit) AfterCommit(dst);
    }
    j->partBytes=0;
    if (!ready) {
        unpin(); RemoveTemporary(j,temp);
        if (j->canceled) Log(j,L"CANCELED",src);
        else if (!replace && (error==ERROR_FILE_EXISTS || error==ERROR_ALREADY_EXISTS)) { ++j->skipped; ManifestSet(j,src,j->failureDestination,ManifestState::Skipped); Log(j,L"SKIP_EXISTS",dst); Log(j,L"SKIP_PRIMARY_NOT_CHECKED",dst); }
        else Fail(j,dst,error);
        restoreOld();
    } else {
        Release(renamedOld); renamedOld=nullptr; // committed: the original stays as name.old, as chosen
        j->committed=true; j->confirmPending=j->confirmPending || !each;
        j->completedBytes=SaturatingSizeAdd(j->completedBytes,(static_cast<ULONGLONG>(info.nFileSizeHigh)<<32)|info.nFileSizeLow);
        ManifestSet(j,src,j->failureDestination,ManifestState::Done,dst);
        ++j->copied; Log(j,check ? L"COPIED_VERIFIED" : L"COPIED_UNVERIFIED",dst);
        if (file.inUse) Log(j,L"COPIED_WHILE_IN_USE",dst); else if (file.snapshot) Log(j,L"COPIED_FROM_SNAPSHOT",dst);
        CountLost(j,lost,dst);
        // CD/DVD files are always read-only; copies of them should be editable.
        if ((attributes&FILE_ATTRIBUTE_READONLY) && VolumeType(src,nullptr,0)==DRIVE_CDROM) { attributes&=~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY); Log(j,L"READONLY_CLEARED_OPTICAL_SOURCE",dst); }
        if (!SetFileAttributesW(dst,attributes)) Fail(j,dst,GetLastError());
    }
    CloseHandle(pin);
    if (ready && j->moving && !RemoveMovedSource(j,src,dst,info,false,checked!=INVALID_HANDLE_VALUE)) {
        Fail(j,src,GetLastError()); ready=false; // Destination is kept; original is never retried as a blind delete.
    }
    unpin();
    Release(temp); Release(unique); Notify(j); return ready;
}
// Same-volume file move: rename the pinned source instead of copying its bytes. Folders are
// recreated and emptied as before so counts stay exact. Any refusal
// (other volume, existing target, open children) returns false and the verified copy path runs.
static bool RenameWithinVolume(Job* j,const wchar_t* src,const wchar_t* dst) {
    if (j->testCancelOnProgress) return false; // That self-test exercises cancellation of the copy path.
    if (GetFileAttributesW(dst)!=INVALID_FILE_ATTRIBUTES || GetLastError()!=ERROR_FILE_NOT_FOUND) return false;
    HANDLE pin=CreateFileW(src,DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if (pin==INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info={};
    bool ok=OpenedInfo(pin,&info) && !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_ENCRYPTED|FILE_ATTRIBUTE_DIRECTORY)) && Continue(j);
    ok=ok && RenameOpened(pin,dst,false);
    CloseHandle(pin);
    if (!ok) return false;
    j->committed=true; ManifestNow(j,src,dst,info,info.nNumberOfLinks>1);
    ++j->copied; ++j->moved; j->completedBytes=SaturatingSizeAdd(j->completedBytes,(static_cast<ULONGLONG>(info.nFileSizeHigh)<<32)|info.nFileSizeLow);
    ManifestSet(j,src,dst,ManifestState::Done);
    Log(j,L"MOVED_BY_RENAME",dst); Notify(j); return true;
}
// Multi-threaded small-file copy: in a copy (not a move), files under 8 MiB whose destination does not exist yet are
// copied, saved, verified and committed by up to four workers, the same steps as CopyOneFile. Every decision (conflicts,
// counters, the log, the retry queue) stays on the job thread, which applies the results in folder order; anything
// unusual found by a worker goes back to the job thread's usual copy.
// Without moving heads larger files gain as well; there the batch ends at 256 MiB, so a cancel or a prompt never waits long.
constexpr ULONGLONG SmallFileBytes=8ull<<20,SolidStateFileBytes=64ull<<20,BatchBytes=256ull<<20; constexpr unsigned BatchFiles=64,BatchWorkers=4;
static ULONGLONG SmallLimit(const Job* j) { return j->acrossFolders ? SolidStateFileBytes : SmallFileBytes; }
enum class SmallOutcome { Serial, Copied, Exists, Canceled, SourceFailed, DestinationFailed };
struct SmallItem { wchar_t* source; wchar_t* destination; SmallOutcome outcome; DWORD error,attributesError; ULONGLONG size,done; bool opticalCleared; unsigned lost; };
// A folder whose files were all queued. It stays pinned until they are copied; then its attributes and times are set.
struct DoneFolder { wchar_t* destination; HANDLE sourcePin,destinationPin; BY_HANDLE_FILE_INFORMATION info; bool created,optical; unsigned after; };
struct SmallBatch { Job* job; volatile LONG next; volatile LONGLONG written; ULONGLONG bytes; unsigned count,folderCount; SmallItem items[BatchFiles]; DoneFolder folders[BatchFiles]; };
static volatile LONG partialSequence=0;
struct SmallCopy { SmallBatch* batch; SmallItem* item; };
static void CountSmall(SmallBatch& batch,SmallItem& it,ULONGLONG done) { InterlockedExchangeAdd64(&batch.written,static_cast<LONGLONG>(done-it.done)); it.done=done; }
static DWORD CALLBACK SmallProgress(LARGE_INTEGER,LARGE_INTEGER transferred,LARGE_INTEGER,LARGE_INTEGER,DWORD,DWORD,HANDLE,HANDLE,LPVOID context) {
    auto copy=static_cast<SmallCopy*>(context); CountSmall(*copy->batch,*copy->item,static_cast<ULONGLONG>(transferred.QuadPart));
    return Running(copy->batch->job) ? PROGRESS_CONTINUE : PROGRESS_CANCEL;
}
static void CopySmall(SmallBatch& batch,SmallItem& it,BYTE* bufferA,BYTE* bufferB) {
    Job* j=batch.job;
    HANDLE pin=CreateFileW(it.source,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,nullptr);
    BY_HANDLE_FILE_INFORMATION info={};
    bool usual=pin!=INVALID_HANDLE_VALUE && OpenedInfo(pin,&info) && !(info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_ENCRYPTED));
    it.size=(static_cast<ULONGLONG>(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    usual=usual && ManifestMatches(j,it.source,it.destination,info.dwFileAttributes,it.size,info.ftLastWriteTime); // the job thread notes a change
    if (usual) { usual=GetFileAttributesW(it.destination)==INVALID_FILE_ATTRIBUTES; DWORD e=GetLastError(); usual=usual && (e==ERROR_FILE_NOT_FOUND || e==ERROR_PATH_NOT_FOUND); }
    usual=usual && it.size<SmallLimit(j) && !TooLargeForTarget(it.destination,it.size);
    auto parent=usual ? Duplicate(it.destination) : nullptr; wchar_t* temp=nullptr;
    if (parent) { *const_cast<wchar_t*>(Leaf(parent))=0; wchar_t name[128]; wsprintfW(name,L".fixmere-%lu-%lu-s%ld.partial",GetCurrentProcessId(),GetTickCount(),InterlockedIncrement(&partialSequence)); temp=Join(parent,name); Release(parent); }
    if (!temp) { if (pin!=INVALID_HANDLE_VALUE) CloseHandle(pin); it.outcome=SmallOutcome::Serial; return; } // the job thread copies (or reports) it the usual way
    BOOL cancel=FALSE; SmallCopy progress={&batch,&it};
    if (!CopyFileExW(it.source,temp,SmallProgress,&progress,&cancel,COPY_FILE_FAIL_IF_EXISTS)) {
        it.error=GetLastError();
        if (it.error!=ERROR_FILE_EXISTS && it.error!=ERROR_ALREADY_EXISTS) RemoveTemporary(j,temp); // a collision belongs to somebody else
        it.outcome=j->canceled ? SmallOutcome::Canceled : SmallOutcome::SourceFailed; Release(temp); CloseHandle(pin); return;
    }
    DWORD attributes=GetFileAttributesW(temp);
    bool ready=attributes!=INVALID_FILE_ATTRIBUTES;
    if (ready && (attributes&FILE_ATTRIBUTE_READONLY)) ready=SetFileAttributesW(temp,attributes&~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY))!=FALSE;
    ready=ready && SaveData(j,temp,!j->confirmAtEnd);
    if (ready && j->verify) ready=VerifyStreams(j,it.source,temp,it.lost,bufferA,bufferB);
    if (ready) {
        HANDLE metadata=CreateFileW(temp,FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if (metadata==INVALID_HANDLE_VALUE) ready=false;
        else { ready=SetFileTime(metadata,&info.ftCreationTime,&info.ftLastAccessTime,&info.ftLastWriteTime)!=FALSE; DWORD e=GetLastError(); CloseHandle(metadata); SetLastError(e); }
    }
    if (ready && !Running(j)) { ready=false; SetLastError(ERROR_REQUEST_ABORTED); }
    DWORD error=GetLastError();
    if (ready) { ready=MoveFileExW(temp,it.destination,j->confirmAtEnd ? 0 : MOVEFILE_WRITE_THROUGH)!=FALSE; error=GetLastError(); }
    if (!ready) {
        RemoveTemporary(j,temp); it.error=error;
        it.outcome=j->canceled ? SmallOutcome::Canceled : error==ERROR_FILE_EXISTS || error==ERROR_ALREADY_EXISTS ? SmallOutcome::Exists : SmallOutcome::DestinationFailed;
    } else {
        it.outcome=SmallOutcome::Copied;
        if ((attributes&FILE_ATTRIBUTE_READONLY) && VolumeType(it.source,nullptr,0)==DRIVE_CDROM) { attributes&=~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY); it.opticalCleared=true; }
        if (!SetFileAttributesW(it.destination,attributes)) it.attributesError=GetLastError();
    }
    Release(temp); CloseHandle(pin);
}
static DWORD WINAPI SmallWorker(void* parameter) {
    auto batch=static_cast<SmallBatch*>(parameter);
    auto a=static_cast<BYTE*>(Allocate(BUFFER_SIZE)),b=static_cast<BYTE*>(Allocate(BUFFER_SIZE+DISK_ALIGNMENT));
    for (LONG i=InterlockedIncrement(&batch->next)-1;i<static_cast<LONG>(batch->count);i=InterlockedIncrement(&batch->next)-1)
        if (a && b) {
            auto& it=batch->items[i]; CopySmall(*batch,it,a,b); CountSmall(*batch,it,it.outcome==SmallOutcome::Copied ? it.size : 0);
        }
    Release(a); Release(b); return 0;
}
static void FinishFolder(Job* j,DoneFolder& f) {
    // A new folder gets the source folder's attributes: hidden folders stay hidden and a folder keeps its own icon.
    if (f.created) {
        DWORD keep=f.info.dwFileAttributes&(FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_ARCHIVE|FILE_ATTRIBUTE_NOT_CONTENT_INDEXED);
        if (f.optical) keep&=~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY);
        if (keep && !SetFileAttributesW(f.destination,keep)) Log(j,L"DIRECTORY_ATTRIBUTES_NOT_SET",f.destination,GetLastError());
    }
    // Children change the folder's times, so the source folder's times are applied last.
    HANDLE stamp=CreateFileW(f.destination,FILE_WRITE_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    bool stamped=stamp!=INVALID_HANDLE_VALUE && SameIdentity(stamp,f.destinationPin) && SetFileTime(stamp,&f.info.ftCreationTime,&f.info.ftLastAccessTime,&f.info.ftLastWriteTime);
    const DWORD error=GetLastError(); if (stamp!=INVALID_HANDLE_VALUE) CloseHandle(stamp);
    if (!stamped) Log(j,L"DIRECTORY_TIMES_NOT_SET",f.destination,error);
    Log(j,L"DIRECTORY",f.destination); CloseHandle(f.destinationPin); CloseHandle(f.sourcePin); Release(f.destination);
}
static bool RunSmallBatch(Job* j,SmallBatch& batch) {
    bool ok=true; unsigned folder=0;
    const auto finishFolders=[&](unsigned copied) { for (;folder<batch.folderCount && batch.folders[folder].after<=copied;++folder) FinishFolder(j,batch.folders[folder]); };
    if (!batch.count) {} // only folders
    else if (InterlockedCompareExchange(&j->canceled,0,0)) ok=false; // not started: nothing to apply
    else {
        batch.job=j; batch.next=0; batch.written=0; HANDLE threads[BatchWorkers]={}; DWORD started=0;
        // One larger file alone gains nothing from a worker: the usual copy shows its own bar.
        const unsigned workers=batch.count==1 && batch.bytes>=SmallFileBytes ? 0 : BatchWorkers;
        for (unsigned i=0;i<workers && i<batch.count;++i) if ((threads[started]=CreateThread(nullptr,0,SmallWorker,&batch,0,nullptr))!=nullptr) ++started;
        wsprintfW(j->current,L"Copying %u small files",batch.count); j->currentDone=0; j->currentSize=0;
        while (started && WaitForMultipleObjects(started,threads,TRUE,120)==WAIT_TIMEOUT) {
            j->partBytes=static_cast<ULONGLONG>(InterlockedCompareExchange64(&batch.written,0,0)); Notify(j); // the total grows while the batch runs
        }
        j->partBytes=0; j->completedBytes=SaturatingSizeAdd(j->completedBytes,static_cast<ULONGLONG>(batch.written));
        for (DWORD i=0;i<started;++i) CloseHandle(threads[i]);
        for (unsigned i=0;i<batch.count;++i) {
            auto& it=batch.items[i]; finishFolders(i); // the log keeps folder order
            if (it.outcome==SmallOutcome::Serial || it.outcome==SmallOutcome::Exists) { if (!CopyNode(j,it.source,it.destination,1)) ok=false; continue; }
            // The same retry context CopyNode gives a file.
            auto oldSource=j->failureSource; auto oldDestination=j->failureDestination; bool oldAllowed=j->retryAllowed,oldCommitted=j->committed;
            j->failureSource=it.source; j->failureDestination=it.destination; j->retryAllowed=true; j->committed=false;
            if (it.outcome==SmallOutcome::Copied) {
                j->committed=true; j->confirmPending=j->confirmAtEnd;
                ManifestSet(j,it.source,it.destination,ManifestState::Done);
                ++j->copied; Log(j,j->verify ? L"COPIED_VERIFIED" : L"COPIED_UNVERIFIED",it.destination);
                CountLost(j,it.lost,it.destination);
                if (it.opticalCleared) Log(j,L"READONLY_CLEARED_OPTICAL_SOURCE",it.destination);
                if (it.attributesError) Fail(j,it.destination,it.attributesError);
            } else if (it.outcome==SmallOutcome::Canceled) { Log(j,L"CANCELED",it.source); ok=false; }
            else { Fail(j,it.outcome==SmallOutcome::SourceFailed ? it.source : it.destination,it.error); ok=false; }
            j->failureSource=oldSource; j->failureDestination=oldDestination; j->retryAllowed=oldAllowed; j->committed=oldCommitted;
        }
    }
    finishFolders(batch.count);
    for (unsigned i=0;i<batch.count;++i) { Release(batch.items[i].source); Release(batch.items[i].destination); }
    batch.count=batch.folderCount=0; batch.bytes=0; Notify(j); return ok;
}
using copy_everything::LinkUse;
static void RecreateLink(Job* j,const wchar_t* dst,const std::wstring& target,DWORD attributes) {
    if (GetFileAttributesW(dst)!=INVALID_FILE_ATTRIBUTES) { Log(j,L"LINK_NAME_TAKEN",dst); return; } // what is there is never replaced by a link
    if (!CreateSymbolicLinkW(dst,copy_everything::relative(dst,target).c_str(),SYMBOLIC_LINK_FLAG_DIRECTORY)) { Log(j,L"LINK_NOT_RECREATED",target.c_str(),GetLastError()); return; }
    if (const DWORD keep=attributes&(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM)) SetFileAttributesW(dst,keep); // of the link itself
    Log(j,L"LINK_RECREATED",dst);
}
static bool CopyNodeInternal(Job* j,const wchar_t* src,const wchar_t* dst,unsigned depth) {
    if (!Continue(j)) return false;
    if (depth>256) { Fail(j,src,ERROR_DIRECTORY); return false; }
    DWORD attributes=PathAttributes(src);
    if (attributes==INVALID_FILE_ATTRIBUTES) { Fail(j,src,GetLastError()); return false; }
    if ((attributes&FILE_ATTRIBUTE_REPARSE_POINT) && OnlineOnly(src)) { Log(j,L"CLOUD_DATA_NOT_LOCAL",src); Fail(j,src,ERROR_CLOUD_FILE_PROVIDER_NOT_RUNNING); return false; }
    if (attributes&FILE_ATTRIBUTE_REPARSE_POINT) if (auto extras=Extras(j)) {
        const auto plan=extras->links.plan(j,src,dst);
        switch (plan.use) {
            case LinkUse::Follow: Log(j,L"LINK_CONTENTS_COPIED",src); return CopyNode(j,plan.target.c_str(),dst,depth+1);
            case LinkUse::Recreate: RecreateLink(j,dst,plan.target,attributes); return true;
            case LinkUse::OwnFolder: Log(j,L"LINK_TO_OWN_FOLDER",src); return true;
            case LinkUse::AppAlias: Log(j,L"APP_ALIAS",src); return true;
            case LinkUse::Nowhere: case LinkUse::TooWide: ++j->skipped; Log(j,plan.use==LinkUse::Nowhere ? L"SKIP_LINK_NOWHERE" : L"SKIP_LINK_TOO_WIDE",src,plan.error); Notify(j); return false;
            case LinkUse::None: break;
        }
    }
    if (attributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_ENCRYPTED)) {
        ++j->skipped; ManifestSet(j,src,dst,ManifestState::Skipped);
        Log(j,(attributes&FILE_ATTRIBUTE_REPARSE_POINT) ? ((attributes&FILE_ATTRIBUTE_DIRECTORY) ? L"SKIP_LINK_SUBTREE" : L"SKIP_LINK_FILE") : ((attributes&FILE_ATTRIBUTE_DIRECTORY) ? L"SKIP_ENCRYPTED_SUBTREE" : L"SKIP_ENCRYPTED_FILE"),src);
        Notify(j); return false;
    }
    if (!(attributes&FILE_ATTRIBUTE_DIRECTORY)) {
        if (!Included(j,src)) {
            WIN32_FILE_ATTRIBUTE_DATA size={}; // the scan planned it too, so the progress has to pass it
            if (GetFileAttributesExW(src,GetFileExInfoStandard,&size)) j->skippedBytes=SaturatingSizeAdd(j->skippedBytes,(static_cast<ULONGLONG>(size.nFileSizeHigh)<<32)|size.nFileSizeLow);
            ++j->filtered; ManifestSet(j,src,dst,ManifestState::Skipped); Log(j,L"SKIP_FILTER",src); return true; }
        return (j->moving && RenameWithinVolume(j,src,dst)) || CopyOneFile(j,src,dst);
    }
    HANDLE sourcePin=INVALID_HANDLE_VALUE;
    wchar_t* canonicalSource=CanonicalDirectory(src,&sourcePin);
    if (!canonicalSource) { Fail(j,src,GetLastError()); return false; }
    // Recheck the opened object; a junction may have replaced the selected path.
    HANDLE noFollow=CreateFileW(src,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    BY_HANDLE_FILE_INFORMATION ni={};
    bool sourceSafe=noFollow!=INVALID_HANDLE_VALUE && OpenedInfo(noFollow,&ni) && !(ni.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && SameIdentity(sourcePin,noFollow);
    if (noFollow!=INVALID_HANDLE_VALUE) CloseHandle(noFollow);
    if (!sourceSafe) { Release(canonicalSource); CloseHandle(sourcePin); Fail(j,src,ERROR_NOT_SUPPORTED); return false; }
    // The destination may not exist yet: canonicalize its parent first.
    auto parent=Duplicate(dst); wchar_t* prospective=nullptr;
    if (parent) {
        wchar_t* at=const_cast<wchar_t*>(Leaf(parent)); auto name=Duplicate(at); *at=0;
        auto cp=CanonicalDirectory(parent);
        if (cp && name) prospective=Join(cp,name);
        Release(cp); Release(name); Release(parent);
    }
    if (!prospective || Within(prospective,canonicalSource)) {
        Release(prospective); Release(canonicalSource); CloseHandle(sourcePin); Fail(j,dst,ERROR_INVALID_PARAMETER); return false;
    }
    Release(prospective); Release(canonicalSource);
    DWORD da=PathAttributes(dst);
    if (da!=INVALID_FILE_ATTRIBUTES && (!(da&FILE_ATTRIBUTE_DIRECTORY) || (da&FILE_ATTRIBUTE_REPARSE_POINT))) {
        CloseHandle(sourcePin); Fail(j,dst,ERROR_NOT_SUPPORTED); return false;
    }
    if (da==INVALID_FILE_ATTRIBUTES && !CreateDirectoryW(dst,nullptr)) { DWORD e=GetLastError(); CloseHandle(sourcePin); Fail(j,dst,e); return false; }
    HANDLE destinationPin=CreateFileW(dst,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    BY_HANDLE_FILE_INFORMATION di={};
    if (destinationPin==INVALID_HANDLE_VALUE || !OpenedInfo(destinationPin,&di) || (di.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) {
        DWORD e=GetLastError(); if (destinationPin!=INVALID_HANDLE_VALUE) CloseHandle(destinationPin); CloseHandle(sourcePin); Fail(j,dst,e ? e : ERROR_NOT_SUPPORTED); return false;
    }
    ++j->directories; ManifestNow(j,src,dst,ni); ManifestSet(j,src,dst,ManifestState::Done);
    wchar_t* pattern=Join(src,L"*");
    if (!pattern) { CloseHandle(destinationPin); CloseHandle(sourcePin); Fail(j,src,ERROR_NOT_ENOUGH_MEMORY); return false; }
    WIN32_FIND_DATAW data={}; HANDLE find=FindFirstFileW(pattern,&data); Release(pattern);
    unsigned errorsBefore=j->errors,skippedBefore=j->skipped; ULONGLONG filteredBefore=j->filtered;
    bool ok=true;
    if (find==INVALID_HANDLE_VALUE) {
        DWORD e=GetLastError(); if (e!=ERROR_FILE_NOT_FOUND) { Fail(j,src,e); ok=false; }
    } else {
        j->retryAllowed=false; // Partial directory retries must use failed children, never the whole tree.
        // The job's own batch is shared by all folders; without one, each folder has a batch and finishes it before the next.
        auto own=j->batch || j->moving || j->isRetry || j->testCancelOnProgress ? nullptr : static_cast<SmallBatch*>(Allocate(sizeof(SmallBatch)));
        auto batch=j->batch ? j->batch : own;
        do {
            if (Equal(data.cFileName,L".") || Equal(data.cFileName,L"..")) continue;
            if (!Continue(j)) { ok=false; break; }
            wchar_t* a=Join(src,data.cFileName); wchar_t* b=Join(dst,data.cFileName);
            const ULONGLONG size=(static_cast<ULONGLONG>(data.nFileSizeHigh)<<32)|data.nFileSizeLow;
            if (batch && a && b && !(data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_ENCRYPTED)) && size<SmallLimit(j) && Included(j,a)) {
                batch->items[batch->count++]={a,b,SmallOutcome::Serial}; batch->bytes+=size;
                if ((batch->count==BatchFiles || (j->batch && batch->bytes>=BatchBytes)) && !RunSmallBatch(j,*batch)) ok=false;
                continue;
            }
            if (batch && (own || !(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) && !RunSmallBatch(j,*batch)) ok=false; // the log keeps folder order
            if (!a || !b) { Fail(j,src,ERROR_NOT_ENOUGH_MEMORY); ok=false; }
            else if (!CopyNode(j,a,b,depth+1)) ok=false;
            Release(a); Release(b);
        } while (FindNextFileW(find,&data));
        DWORD e=GetLastError();
        if (own) { if (!RunSmallBatch(j,*own)) ok=false; Release(own); }
        if (!j->canceled && e!=ERROR_NO_MORE_FILES) { Fail(j,src,e); ok=false; }
        FindClose(find);
    }
    DoneFolder done={Duplicate(dst),sourcePin,destinationPin,ni,da==INVALID_FILE_ATTRIBUTES,VolumeType(src,nullptr,0)==DRIVE_CDROM};
    if (!done.destination) { CloseHandle(destinationPin); CloseHandle(sourcePin); Fail(j,dst,ERROR_NOT_ENOUGH_MEMORY); return false; }
    if (!j->batch) FinishFolder(j,done);
    else {
        if (j->batch->folderCount==BatchFiles && !RunSmallBatch(j,*j->batch)) ok=false;
        done.after=j->batch->count; j->batch->folders[j->batch->folderCount++]=done;
    }
    if (j->moving && ok && !j->canceled && j->errors==errorsBefore && j->skipped==skippedBefore && j->filtered==filteredBefore) {
        // File size/mtime changes as children move; identity is still checked.
        HANDLE cleanup=CreateFileW(src,DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION now={};
        bool same=cleanup!=INVALID_HANDLE_VALUE && OpenedInfo(cleanup,&now) && !(now.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) &&
            now.dwVolumeSerialNumber==ni.dwVolumeSerialNumber && now.nFileIndexHigh==ni.nFileIndexHigh && now.nFileIndexLow==ni.nFileIndexLow;
        bool removed=same && DeleteOpened(cleanup); DWORD error=GetLastError();
        // Before Windows 10 a deleted folder stays until the size count, which may be looking at it, lets go.
        for (int tries=0;same && !removed && error==ERROR_DIR_NOT_EMPTY && tries<50 && !SizeServiceIdle();++tries) { Sleep(20); removed=DeleteOpened(cleanup); error=GetLastError(); }
        if (cleanup!=INVALID_HANDLE_VALUE) CloseHandle(cleanup);
        if (!removed) { Fail(j,src,error ? error : ERROR_DIR_NOT_EMPTY); ok=false; }
        else Log(j,L"MOVE_EMPTY_DIRECTORY_REMOVED",src);
    }
    return ok;
}
static bool PinTaskParent(Job* j,const wchar_t* path,HANDLE& pin) {
    auto parent=Duplicate(path);
    if (parent) *const_cast<wchar_t*>(Leaf(parent))=0;
    auto canonical=parent ? CanonicalDirectory(parent,&pin) : nullptr;
    const DWORD error=GetLastError();
    const bool permitted=canonical && Within(canonical,parent) && Within(parent,canonical);
    if (!permitted) Fail(j,path,canonical ? ERROR_NOT_SUPPORTED : error ? error : ERROR_PATH_NOT_FOUND);
    Release(canonical); Release(parent);
    return permitted;
}
bool CopyNode(Job* j,const wchar_t* src,const wchar_t* dst,unsigned depth) {
    auto oldSource=j->failureSource; auto oldDestination=j->failureDestination;
    bool oldAllowed=j->retryAllowed,oldCommitted=j->committed;
    j->failureSource=src; j->failureDestination=dst; j->retryAllowed=true; j->committed=false;
    HANDLE sourceParent=INVALID_HANDLE_VALUE,destinationParent=INVALID_HANDLE_VALUE;
    const bool compareTask=j->compareCopy && depth==0;
    const bool permitted=(!compareTask || PinTaskParent(j,src,sourceParent)) &&
        (!(j->isRetry || compareTask) || PinTaskParent(j,dst,destinationParent));
    bool ok=permitted && CopyNodeInternal(j,src,dst,depth);
    if (sourceParent!=INVALID_HANDLE_VALUE) CloseHandle(sourceParent);
    if (destinationParent!=INVALID_HANDLE_VALUE) CloseHandle(destinationParent);
    j->failureSource=oldSource; j->failureDestination=oldDestination; j->retryAllowed=oldAllowed; j->committed=oldCommitted;
    return ok;
}
// found: what the folder listing already told about this item. targetMissing: the folder it goes to does not exist yet.
static bool ScanNode(Job* j,const wchar_t* src,const wchar_t* dst,unsigned depth,const WIN32_FIND_DATAW* found=nullptr,bool targetMissing=false) {
    if (!Continue(j)) return false;
    CopyText(j->current,1024,Leaf(src)); Notify(j);
    WIN32_FILE_ATTRIBUTE_DATA data={};
    if (found) { data.dwFileAttributes=found->dwFileAttributes; data.nFileSizeHigh=found->nFileSizeHigh; data.nFileSizeLow=found->nFileSizeLow; data.ftLastWriteTime=found->ftLastWriteTime; }
    else ++j->scanQueries;
    if (depth>256 || (!found && !GetFileAttributesExW(src,GetFileExInfoStandard,&data))) { ++j->scanErrors; j->manifestScanIncomplete=true; return true; }
    if (data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) data.dwFileAttributes=found ? FoundAttributes(src,*found) : PathAttributes(src);
    if (data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) if (auto extras=Extras(j)) {
        const auto plan=extras->links.plan(j,src,dst);
        if (plan.use==LinkUse::Follow) return ScanNode(j,plan.target.c_str(),dst,depth+1,nullptr,targetMissing);
        if (plan.use==LinkUse::Nowhere || plan.use==LinkUse::TooWide) { ++j->scanSkipped; return true; }
        if (plan.use!=LinkUse::None) return true;
    }
    if (!ManifestAdd(j,src,dst,data)) return false;
    if (data.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_ENCRYPTED)) { ++j->scanSkipped; return true; }
    DWORD target=INVALID_FILE_ATTRIBUTES;
    if (!targetMissing) {
        ++j->scanQueries; target=PathAttributes(dst); const DWORD error=GetLastError();
        if (target==INVALID_FILE_ATTRIBUTES) { targetMissing=error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND; if (!targetMissing) ++j->scanErrors; }
    }
    if (!(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) {
        ++j->plannedFiles;
        ULONGLONG size=(static_cast<ULONGLONG>(data.nFileSizeHigh)<<32)|data.nFileSizeLow;
        if (TooLargeForTarget(dst,size)) ++j->oversized;
        if (~static_cast<ULONGLONG>(0)-j->plannedBytes<size) { ++j->scanErrors; return true; }
        j->plannedBytes+=size;
        if (target!=INVALID_FILE_ATTRIBUTES) {
            if (target&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)) ++j->scanErrors;
            else ++j->collisions;
        }
        return true;
    }
    // Pin the source and inspect the opened object without following reparse
    // points. Preflight must not walk out through a junction or create targets.
    HANDLE pin=CreateFileW(src,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    BY_HANDLE_FILE_INFORMATION info={};
    if (pin==INVALID_HANDLE_VALUE || !OpenedInfo(pin,&info) || (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) {
        if (pin!=INVALID_HANDLE_VALUE) CloseHandle(pin);
        ++j->scanErrors; j->manifestScanIncomplete=true; return true;
    }
    ++j->plannedDirectories;
    if (target!=INVALID_FILE_ATTRIBUTES && (!(target&FILE_ATTRIBUTE_DIRECTORY) || (target&FILE_ATTRIBUTE_REPARSE_POINT))) ++j->scanErrors;
    wchar_t* pattern=Join(src,L"*");
    if (!pattern) { CloseHandle(pin); ++j->scanErrors; j->manifestScanIncomplete=true; return true; }
    WIN32_FIND_DATAW child={}; HANDLE find=FindFirstFileW(pattern,&child); Release(pattern);
    bool ok=true;
    if (find==INVALID_HANDLE_VALUE) { if (GetLastError()!=ERROR_FILE_NOT_FOUND) { ++j->scanErrors; j->manifestScanIncomplete=true; } }
    else {
        for (;;) {
            if (!Equal(child.cFileName,L".") && !Equal(child.cFileName,L"..")) {
                wchar_t* a=Join(src,child.cFileName); wchar_t* b=Join(dst,child.cFileName);
                if (!a || !b) { ++j->scanErrors; j->manifestScanIncomplete=true; }
                else ok=ScanNode(j,a,b,depth+1,&child,targetMissing);
                Release(a); Release(b);
                if (!ok) break;
            }
            if (!FindNextFileW(find,&child)) { if (GetLastError()!=ERROR_NO_MORE_FILES) { ++j->scanErrors; j->manifestScanIncomplete=true; } break; }
        }
        FindClose(find);
    }
    CloseHandle(pin); return ok;
}
bool ScanJob(Job* j) {
    if (!j->moving) copy_everything::allowProtected();
    delete j->extras; j->extras=nullptr;
    delete j->manifest; j->manifest=new(std::nothrow) TransferManifest;
    j->manifestIncomplete=!j->manifest; j->manifestScanIncomplete=false;
    if (!j->manifest) { ++j->scanErrors; return false; }
    j->plannedFiles=0; j->plannedDirectories=0; j->plannedBytes=0;
    j->collisions=0; j->scanSkipped=0; j->scanErrors=0; j->oversized=0; j->scanQueries=0; j->scanning=true;
    bool ok=true; HoldSizeScans(true);
    for (Task* t=j->first;t && ok;t=t->next) ok=ScanNode(j,t->source,t->destination,0);
    HoldSizeScans(false);
    j->scanning=false; if (j->manifestIncomplete) Log(j,L"MANIFEST_INCOMPLETE",j->sourceLabel ? j->sourceLabel : L"");
    return ok && !j->canceled && !j->manifestIncomplete;
}
// The volume a file is or will be on, as \\?\Volume{...}: taken from its opened folder, so a link in the path cannot name another one.
static void VolumeOf(const wchar_t* path,wchar_t (&volume)[64]) {
    volume[0]=0; auto parent=Duplicate(path); if (parent) *const_cast<wchar_t*>(Leaf(parent))=0;
    auto canonical=parent ? CanonicalDirectory(parent) : nullptr;
    if (canonical && wcsncmp(canonical,L"\\\\?\\Volume{",11)==0 && Length(canonical)>=49 && canonical[48]==L'\\') lstrcpynW(volume,canonical,49);
    Release(canonical); Release(parent);
}
static bool NoMovingHeads(const wchar_t* volume) {
    HANDLE h=volume[0] ? CreateFileW(volume,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr) : INVALID_HANDLE_VALUE;
    if (h==INVALID_HANDLE_VALUE) return false;
    STORAGE_PROPERTY_QUERY query={StorageDeviceSeekPenaltyProperty,PropertyStandardQuery}; DEVICE_SEEK_PENALTY_DESCRIPTOR seek={}; DWORD got=0;
    const bool known=DeviceIoControl(h,IOCTL_STORAGE_QUERY_PROPERTY,&query,sizeof(query),&seek,sizeof(seek),&got,nullptr) && got>=sizeof(seek);
    CloseHandle(h); return known && !seek.IncursSeekPenalty;
}
// The disks behind a path, one bit each. Two network folders count as one place: they share the network cable.
constexpr ULONGLONG NetworkDrive=1ull<<62,UnknownDrive=1ull<<63;
static ULONGLONG DrivesOf(const wchar_t* path,ULONGLONG& slow) {
    wchar_t volume[64]; VolumeOf(path,volume);
    if (!volume[0]) {
        const wchar_t root[4]={path[0],L':',L'\\',0}; const bool share=(path[0]==L'\\' && path[1]==L'\\' && path[2]!=L'?' && path[2]!=L'.') || !wcsncmp(path,L"\\\\?\\UNC\\",8);
        if (share || (path[0] && path[1]==L':' && GetDriveTypeW(root)==DRIVE_REMOTE)) { slow|=NetworkDrive; return NetworkDrive; }
        return UnknownDrive;
    }
    struct { VOLUME_DISK_EXTENTS head; DISK_EXTENT more[31]; } disks={}; DWORD got=0; ULONGLONG bits=0;
    HANDLE h=CreateFileW(volume,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
    const bool known=h!=INVALID_HANDLE_VALUE && DeviceIoControl(h,IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS,nullptr,0,&disks,sizeof(disks),&got,nullptr) && disks.head.NumberOfDiskExtents;
    if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
    for (DWORD i=0;known && i<disks.head.NumberOfDiskExtents;++i) { const DWORD n=disks.head.Extents[i].DiskNumber; bits|=n<62 ? 1ull<<n : UnknownDrive; }
    if (!bits) return UnknownDrive;
    if (!NoMovingHeads(volume)) slow|=bits;
    return bits;
}
static void NoteDrives(Job* j) {
    j->readsFrom=j->writesTo=j->slowDrives=0; const Task* before=nullptr;
    const auto sameFolder=[](const wchar_t* a,const wchar_t* b) { const auto n=Leaf(a)-a; return n==Leaf(b)-b && !wcsncmp(a,b,static_cast<size_t>(n)); };
    for (const Task* t=j->first;t && Continue(j);before=t,t=t->next) {
        if (!before || !sameFolder(t->source,before->source)) j->readsFrom|=DrivesOf(t->source,j->slowDrives);
        if (!before || !sameFolder(t->destination,before->destination)) j->writesTo|=DrivesOf(t->destination,j->slowDrives);
    }
    if (j->moving) j->writesTo|=j->readsFrom; // the originals are deleted
}
bool ShareDrive(const Job* a,const Job* b) {
    if (!a->readsFrom || !b->readsFrom || ((a->readsFrom|a->writesTo|b->readsFrom|b->writesTo)&UnknownDrive)) return true;
    return (a->writesTo&b->writesTo) || ((a->readsFrom|a->writesTo)&(b->readsFrom|b->writesTo)&(a->slowDrives|b->slowDrives)); // an SSD reads for one while it writes for another
}
bool TouchSameFiles(const Job* a,const Job* b) {
    if (a->readsFrom && b->readsFrom && !((a->readsFrom|a->writesTo|b->readsFrom|b->writesTo)&(UnknownDrive|NetworkDrive)) && !(a->writesTo&(b->readsFrom|b->writesTo)) && !(b->writesTo&a->readsFrom)) return false;
    const auto meet=[](const wchar_t* x,const wchar_t* y) { return Within(x,y) || Within(y,x); };
    unsigned looked=0;
    for (const Task* t=a->first;t;t=t->next) for (const Task* u=b->first;u;u=u->next) {
        if (++looked>200000) return true; // shortcut: two very long selections on one drive count as touching, compare folder groups when that is in the way
        if (meet(t->source,u->destination) || meet(t->destination,u->source) || meet(t->destination,u->destination) || ((a->moving || b->moving) && meet(t->source,u->source))) return true;
    }
    return false;
}
// Everything copied so far reaches the drive. A failure is an error of the job: nothing on that volume counts as safe.
static void ConfirmCopies(Job* j) {
    const bool pending=j->confirmPending; j->confirmAtEnd=j->confirmPending=false;
    if (!pending) return;
    CopyText(j->current,1024,L"Making sure the copies are on the drive..."); j->lastUpdate=0; Notify(j);
    if (ConfirmVolume(j->confirmVolume,false)) { Log(j,L"CONFIRMED_ON_DRIVE",j->confirmPath); return; }
    const DWORD error=GetLastError(); j->notConfirmed=true; Log(j,L"NOT_CONFIRMED_ON_DRIVE",j->confirmPath);
    Fail(j,j->confirmPath,error);
    for (Task* t=j->first;t;t=t->next) t->recovered=false; // a retried item stays in the list
}
// Before each task: where it writes decides how it is confirmed and whether folders share a batch.
static void ChooseTarget(Job* j,const Task* t,const Task* before) {
    const auto sameFolder=[](const wchar_t* a,const wchar_t* b) { const auto n=Leaf(a)-a; return n==Leaf(b)-b && !wcsncmp(a,b,static_cast<size_t>(n)); };
    if (j->moving || (before && sameFolder(t->source,before->source) && sameFolder(t->destination,before->destination))) return;
    wchar_t target[64],source[64]; VolumeOf(t->destination,target); VolumeOf(t->source,source);
    if (j->batch) RunSmallBatch(j,*j->batch);
    if (!before || !Equal(target,j->confirmVolume)) {
        ConfirmCopies(j); CopyText(j->confirmVolume,64,target); j->confirmPath=t->destination;
        j->confirmAtEnd=j->plannedFiles>=ConfirmTogetherFrom && target[0] && ConfirmVolume(target,true); // otherwise each file is confirmed
    }
    j->acrossFolders=!j->isRetry && !j->testCancelOnProgress && !j->compareCopy && NoMovingHeads(target) && (Equal(source,target) || NoMovingHeads(source));
    if (!j->acrossFolders) { Release(j->batch); j->batch=nullptr; }
    else if (!j->batch) j->batch=static_cast<SmallBatch*>(Allocate(sizeof(SmallBatch)));
}
// Chosen single files are copied together like the files of a folder.
static bool QueueSmallFile(Job* j,const Task* t) {
    WIN32_FILE_ATTRIBUTE_DATA data={};
    if (!GetFileAttributesExW(t->source,GetFileExInfoStandard,&data) || (data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)) return false;
    if ((data.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_ENCRYPTED)) || data.nFileSizeHigh || data.nFileSizeLow>=SmallLimit(j) || !Included(j,t->source)) { RunSmallBatch(j,*j->batch); return false; }
    auto a=Duplicate(t->source),b=Duplicate(t->destination);
    if (!a || !b) { Release(a); Release(b); RunSmallBatch(j,*j->batch); return false; }
    j->batch->items[j->batch->count++]={a,b,SmallOutcome::Serial}; j->batch->bytes+=data.nFileSizeLow;
    if (j->batch->count==BatchFiles || j->batch->bytes>=BatchBytes) RunSmallBatch(j,*j->batch);
    return true;
}
// Reconcile every reviewed item after all workers and storage confirmation.
static void ReconcileManifest(Job* j) {
    if (!j->manifest || j->canceled) return;
    CopyText(j->current,1024,L"Checking that reviewed files reached their destinations..."); j->lastUpdate=0; Notify(j);
    const unsigned beforeErrors=j->errors;
    if (j->manifestIncomplete || j->manifestScanIncomplete) {
        ++j->errors; Log(j,L"MANIFEST_INCOMPLETE",j->sourceLabel ? j->sourceLabel : L"");
    }
    for (const auto& item:j->manifest->entries) {
        if (!Continue(j)) break;
        const auto& e=item.second; const auto* src=item.first.first.c_str(); const auto* planned=item.first.second.c_str();
        const auto* actual=e.actual.empty() ? planned : e.actual.c_str();
        DWORD why=0;
        if (e.state==ManifestState::Pending) why=ERROR_FILE_NOT_FOUND;
        else if (e.state==ManifestState::Done) {
            WIN32_FILE_ATTRIBUTE_DATA data={};
            if (!GetFileAttributesExW(actual,GetFileExInfoStandard,&data)) why=GetLastError();
            else {
                const DWORD attrs=(data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) ? PathAttributes(actual) : data.dwFileAttributes;
                if ((attrs&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))!=(e.attributes&FILE_ATTRIBUTE_DIRECTORY) ||
                    (!(e.attributes&FILE_ATTRIBUTE_DIRECTORY) && ((static_cast<ULONGLONG>(data.nFileSizeHigh)<<32)|data.nFileSizeLow)!=e.size)) why=ERROR_FILE_INVALID;
            }
        }
        if (!why) continue;
        Log(j,e.state==ManifestState::Pending ? L"MANIFEST_NOT_TRANSFERRED" : L"MANIFEST_DESTINATION_MISMATCH",src,why);
        j->failureSource=src; j->failureDestination=planned; j->retryAllowed=!(e.attributes&FILE_ATTRIBUTE_DIRECTORY); j->committed=false;
        // A renamed Keep Both destination is never silently retried over a different file.
        if (!e.actual.empty() || (j->moving && e.state==ManifestState::Done)) j->retryAllowed=false;
        Fail(j,actual,why);
        j->failureSource=j->failureDestination=nullptr; j->retryAllowed=false;
        if (j->canceled) break;
    }
    if (j->errors!=beforeErrors || j->canceled) for (Task* t=j->first;t;t=t->next) t->recovered=false;
    if (!j->errors && !j->skipped && !j->filtered && !j->canceled && !j->extraDataLost && !j->zoneLost && !j->listingIncomplete)
        Log(j,L"MANIFEST_RECONCILED",j->destinationLabel ? j->destinationLabel : L"");
}
DWORD WINAPI RunJob(void* parameter) {
    auto j=static_cast<Job*>(parameter);
    if (j->moving) j->verify=true; else copy_everything::allowProtected();
    if (j->preflight) {
        // The review opens at once and shows the count while it runs. It may still use this job, so its answer is waited for even after a cancel.
        const bool asked=j->window && PostMessageW(j->window,WM_JOB_REVIEW,j->id,reinterpret_cast<LPARAM>(j));
        bool ready=ScanJob(j); if (ready) NoteDrives(j); // before the count is given as finished: the review then suggests to start or to wait
        if (!ready) InterlockedExchange(&j->canceled,1);
        InterlockedExchange(&j->counted,1);
        if (asked) ready=WaitForSingleObject(j->reviewEvent,INFINITE)==WAIT_OBJECT_0 && j->reviewAccepted && ready;
        if (!asked || !ready) InterlockedExchange(&j->canceled,1);
    }
    if (j->turn && !j->canceled) WaitForSingleObject(j->turn,INFINITE); // reviewed; the transfers before it come first
    j->copyStarted=GetTickCount(); j->pausedMilliseconds=0;
    const Task* before=nullptr;
    for (Task* t=j->first; t && Continue(j); t=t->next) {
        t->attempted=true; ChooseTarget(j,t,before); before=t;
        if (j->batch && QueueSmallFile(j,t)) continue;
        const auto skipped=j->skipped,errors=j->errors;
        const auto filtered=j->filtered;
        const bool ok=CopyNode(j,t->source,t->destination);
        t->recovered=ok && j->skipped==skipped && j->errors==errors && j->filtered==filtered;
        j->currentDone=0; j->currentSize=0;
    }
    if (j->batch) RunSmallBatch(j,*j->batch);
    if (j->extras) j->extras->shadows.close();
    RemoveLeftovers(j);
    ConfirmCopies(j); // also after a cancel: the finished copies are kept
    ReconcileManifest(j);
    if (j->log!=INVALID_HANDLE_VALUE) { Log(j,j->canceled ? L"JOB_CANCELED" : j->notConfirmed ? L"JOB_FINISHED_NOT_CONFIRMED" : j->errors || j->skipped || j->filtered || j->extraDataLost || j->zoneLost || j->listingIncomplete ? L"JOB_FINISHED_INCOMPLETE" : L"JOB_FINISHED",L""); if (!FlushFileBuffers(j->log)) j->logFailed=true; }
    Notify(j,true);
    if (j->window) PostMessageW(j->window,WM_JOB_FINISHED,j->id,0);
    return 0;
}
