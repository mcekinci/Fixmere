#pragma once
// What lets a copy bring everything: the right to read protected files, a shadow copy for locked ones, and what to do with a link.
// Only copies use it. A move deletes the originals, so it keeps to what it can open the normal way.
#include "fixmere.hpp"
#include <functional>
#include <map>
#include <string>
#include <vector>
#include <vss.h>
#include <vswriter.h>
#include <vsbackup.h>
#include <winioctl.h>
namespace copy_everything {
using Text=std::wstring;
// Windows then opens protected folders for reading, for administrators only. The permissions of the source stay as they are.
inline void allowProtected() {
    static const bool once=[] {
        HANDLE token=nullptr; if (!OpenProcessToken(GetCurrentProcess(),TOKEN_ADJUST_PRIVILEGES|TOKEN_QUERY,&token)) return false;
        TOKEN_PRIVILEGES p={1}; p.Privileges[0].Attributes=SE_PRIVILEGE_ENABLED;
        const bool ok=LookupPrivilegeValueW(nullptr,L"SeBackupPrivilege",&p.Privileges[0].Luid) && AdjustTokenPrivileges(token,FALSE,&p,0,nullptr,nullptr);
        CloseHandle(token); return ok;
    }();
    (void)once;
}
constexpr DWORD ShareAll=FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE;
// Where a path really is, links followed. Empty: it leads nowhere (GetLastError says why).
inline Text realPath(const wchar_t* path,DWORD* attributes=nullptr) {
    HANDLE h=CreateFileW(path,FILE_READ_ATTRIBUTES,ShareAll,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if (h==INVALID_HANDLE_VALUE) return L"";
    Text real(PATH_LIMIT,L'\0'); BY_HANDLE_FILE_INFORMATION info={}; const bool known=GetFileInformationByHandle(h,&info)!=FALSE;
    DWORD n=GetFinalPathNameByHandleW(h,&real[0],PATH_LIMIT,VOLUME_NAME_DOS);
    if (!n) n=GetFinalPathNameByHandleW(h,&real[0],PATH_LIMIT,VOLUME_NAME_GUID); // a volume without a letter
    const DWORD error=GetLastError(); CloseHandle(h); SetLastError(error);
    if (!known || !n || n>=PATH_LIMIT) return L"";
    if (attributes) *attributes=info.dwFileAttributes;
    real.resize(n); return real;
}
inline Text parentOf(const wchar_t* path) { return Text(path,static_cast<size_t>(Leaf(path)-path)); }
inline DWORD linkTag(const wchar_t* path) {
    WIN32_FIND_DATAW found={}; HANDLE find=FindFirstFileW(path,&found); if (find==INVALID_HANDLE_VALUE) return 0; FindClose(find);
    return found.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT ? found.dwReserved0 : 0;
}
enum class LinkUse { None,Follow,Recreate,OwnFolder,AppAlias,Nowhere,TooWide }; // None: no link this can handle. Recreate: folders only
struct LinkPlan { LinkUse use=LinkUse::None; Text target; DWORD error=0; }; // target: Follow: the real source, Recreate: the copied item
struct Root { Text source,destination; };
class Links {
    std::vector<Root> selected,followed; std::vector<Text> targets; std::map<std::pair<Text,Text>,LinkPlan> plans; bool ready=false;
    void prepare(const Job* j) {
        ready=true; Text before;
        for (const Task* t=j->first;t;t=t->next) {
            if (!linkTag(t->source) || !(GetFileAttributesW(t->source)&FILE_ATTRIBUTE_REPARSE_POINT) || CloudTag(linkTag(t->source))) { const auto real=realPath(t->source); if (!real.empty()) selected.push_back({real,t->destination}); }
            const auto parent=parentOf(t->destination); if (parent==before) continue;
            before=parent; const auto real=realPath(parent.c_str()); if (!real.empty()) targets.push_back(real);
        }
    }
    LinkPlan decide(const Job* j,const wchar_t* source,const wchar_t* destination) {
        LinkPlan plan; const DWORD tag=linkTag(source);
        if (tag==0x8000001Bu) { plan.use=LinkUse::AppAlias; return plan; } // IO_REPARSE_TAG_APPEXECLINK: Windows makes it again with the app
        if (tag!=IO_REPARSE_TAG_SYMLINK && tag!=IO_REPARSE_TAG_MOUNT_POINT) return plan;
        if (!ready) prepare(j);
        DWORD attributes=0; const Text real=realPath(source,&attributes);
        if (real.empty()) { plan.error=GetLastError(); plan.use=LinkUse::Nowhere; return plan; }
        if (!(attributes&FILE_ATTRIBUTE_DIRECTORY)) { plan.target=real; plan.use=LinkUse::Follow; return plan; } // one file: the copy also works on a drive that cannot hold links
        const auto inside=[](const Text& a,const Text& b) { return Within(a.c_str(),b.c_str()); };
        for (const auto* roots:{&selected,&followed}) for (const auto& root:*roots) if (inside(real,root.source)) {
            const Text self=realPath(parentOf(source).c_str());
            if (inside(self,real)) { plan.use=LinkUse::OwnFolder; return plan; } // making it again would make a loop
            Text rest=real.substr(root.source.size()); if (!rest.empty() && rest[0]!=L'\\') rest.insert(0,1,L'\\');
            plan.target=root.destination+rest; plan.use=LinkUse::Recreate; return plan;
        }
        for (const auto& t:targets) if (inside(t,real)) { plan.use=LinkUse::TooWide; return plan; }
        for (const auto& root:selected) if (inside(root.source,real)) { plan.use=LinkUse::TooWide; return plan; }
        followed.push_back({real,destination}); plan.target=real; plan.use=LinkUse::Follow; return plan;
    }
public:
    // The count and the copy get the same answer.
    LinkPlan plan(const Job* j,const wchar_t* source,const wchar_t* destination) {
        try {
            const auto key=std::make_pair(Text(source),Text(destination)); const auto at=plans.find(key); if (at!=plans.end()) return at->second;
            return plans[key]=decide(j,source,destination);
        } catch (...) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return {}; }
    }
};
// From the folder of a new link to its target, so the copy still works under another drive letter.
inline Text relative(const Text& link,const Text& target) {
    const auto parts=[](const Text& s) { std::vector<Text> out; for (size_t at=0;at<=s.size();) { size_t end=s.find(L'\\',at); if (end==Text::npos) end=s.size(); out.push_back(s.substr(at,end-at)); at=end+1; } return out; };
    const auto a=parts(link),b=parts(target); size_t same=0;
    while (same+1<a.size() && same<b.size() && CompareStringOrdinal(a[same].c_str(),-1,b[same].c_str(),-1,TRUE)==CSTR_EQUAL) ++same;
    const size_t root=target.compare(0,8,L"\\\\?\\UNC\\")==0 ? 6 : target.compare(0,2,L"\\\\")==0 ? 4 : 1; // nothing in common below the drive or share: only the full path works
    if (same<root) return target;
    Text out; for (size_t i=same+1;i<a.size();++i) out+=L"..\\";
    for (size_t i=same;i<b.size();++i) out+=(i>same ? L"\\" : L"")+b[i];
    return out.empty() ? L"." : out;
}
// A snapshot of a volume for this job alone. Windows removes it when the job lets go of it, also after a crash.
class Shadows {
    HMODULE library=nullptr; bool com=false; std::map<Text,Text> devices; std::vector<IVssBackupComponents*> held;
    static bool finish(IVssAsync* work,const std::function<bool()>& go) {
        if (!work) return false;
        HRESULT state=S_OK; bool ok=true;
        while (ok && SUCCEEDED(work->Wait(200)) && SUCCEEDED(work->QueryStatus(&state,nullptr)) && state==VSS_S_ASYNC_PENDING) if (!go()) { work->Cancel(); ok=false; }
        work->Release(); return ok && state==VSS_S_ASYNC_FINISHED;
    }
    Text take(const Text& volume,const std::function<bool()>& go) {
        using Create=HRESULT(WINAPI*)(IVssBackupComponents**); using Free=void(WINAPI*)(VSS_SNAPSHOT_PROP*);
        if (!library) library=LoadLibraryExW(L"vssapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto create=library ? reinterpret_cast<Create>(reinterpret_cast<ULONG_PTR>(GetProcAddress(library,"CreateVssBackupComponentsInternal"))) : nullptr;
        const auto free=library ? reinterpret_cast<Free>(reinterpret_cast<ULONG_PTR>(GetProcAddress(library,"VssFreeSnapshotPropertiesInternal"))) : nullptr;
        if (!create || !free) return L"";
        if (!com && FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return L"";
        com=true; IVssBackupComponents* vss=nullptr; if (FAILED(create(&vss)) || !vss) return L"";
        held.push_back(vss); GUID set={},id={}; IVssAsync* work=nullptr; Text name=volume,device; BOOL can=FALSE;
        // Without the programs' own help: the files are as after a power cut, which Outlook and databases are made for.
        if (FAILED(vss->InitializeForBackup()) || FAILED(vss->SetContext(VSS_CTX_FILE_SHARE_BACKUP)) || FAILED(vss->SetBackupState(false,false,VSS_BT_COPY,false)) ||
            FAILED(vss->IsVolumeSupported(GUID_NULL,&name[0],&can)) || !can || FAILED(vss->StartSnapshotSet(&set)) || FAILED(vss->AddToSnapshotSet(&name[0],GUID_NULL,&id)) ||
            FAILED(vss->DoSnapshotSet(&work)) || !finish(work,go)) return L"";
        VSS_SNAPSHOT_PROP p={}; if (FAILED(vss->GetSnapshotProperties(id,&p))) return L"";
        if (p.m_pwszSnapshotDeviceObject) device=p.m_pwszSnapshotDeviceObject;
        free(&p); return device;
    }
public:
    Shadows()=default; Shadows(const Shadows&)=delete; Shadows& operator=(const Shadows&)=delete;
    ~Shadows() { close(); }
    void close() { for (auto* v:held) v->Release(); held.clear(); devices.clear(); if (com) CoUninitialize(); com=false; if (library) FreeLibrary(library); library=nullptr; } // on the thread that took them
    // The same file in a snapshot of its volume; empty when Windows cannot make one (network, FAT, 32-bit Files on 64-bit Windows).
    Text path(const wchar_t* source,const std::function<bool()>& go) {
        try {
            HANDLE pin=INVALID_HANDLE_VALUE; auto folder=CanonicalDirectory(parentOf(source).c_str(),&pin); if (pin!=INVALID_HANDLE_VALUE) CloseHandle(pin);
            const Text real=folder ? folder : L""; Release(folder);
            if (real.compare(0,11,L"\\\\?\\Volume{") || real.size()<49) return L"";
            const Text volume=real.substr(0,49); auto at=devices.find(volume); if (at==devices.end()) at=devices.emplace(volume,take(volume,go)).first;
            if (at->second.empty()) return L"";
            Text rest=real.substr(48); if (rest.back()!=L'\\') rest+=L'\\';
            return at->second+rest+Leaf(source);
        } catch (...) { return L""; }
    }
};
}
struct CopyExtras { copy_everything::Links links; copy_everything::Shadows shadows; };
