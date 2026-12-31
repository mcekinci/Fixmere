#pragma once
// Moves items to the Recycle Bin without Windows' own progress window: that window crashes the whole program when Esc reaches it
// while it is being set up (DUI70.dll, Windows 11 build 26300; a bare SHFileOperation call has it too). Windows' questions still appear.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <functional>
#include <set>
#include <string>
#include <vector>
namespace recycle {
using Step=std::function<bool(unsigned done,unsigned total)>; // false stops before the next item
struct NoCase { bool operator()(const std::wstring& a,const std::wstring& b) const { return CompareStringOrdinal(a.c_str(),-1,b.c_str(),-1,TRUE)==CSTR_LESS_THAN; } };
struct Sink : IFileOperationProgressSink {
    const Step& step; std::set<std::wstring,NoCase> chosen; unsigned done=0,items; HRESULT failure=S_OK; bool stopped=false;
    Sink(const Step& s,const std::vector<std::wstring>& paths):step(s),chosen(paths.begin(),paths.end()),items(static_cast<unsigned>(paths.size())) {}
    HRESULT go() { stopped=stopped || !step(done,items); return stopped ? HRESULT_FROM_WIN32(ERROR_CANCELLED) : S_OK; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override { if (id==IID_IUnknown || id==__uuidof(IFileOperationProgressSink)) { *out=this; return S_OK; } *out=nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; } // lives on the caller's stack
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD,IShellItem*,LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD,IShellItem*,IShellItem*,LPCWSTR,HRESULT,IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD,IShellItem*) override { return go(); }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD,IShellItem* item,HRESULT result,IShellItem*) override {
        if (FAILED(result)) { if (SUCCEEDED(failure)) failure=result; return S_OK; }
        PWSTR path=nullptr; // a permanent delete also reports every item inside a folder: those do not count
        if (item && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)) && path) { done+=static_cast<unsigned>(chosen.erase(path)); CoTaskMemFree(path); }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD,IShellItem*,LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD,IShellItem*,LPCWSTR,LPCWSTR,DWORD,HRESULT,IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT,UINT) override { return go(); }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
};
struct Result { HRESULT error=S_OK; bool stopped=false; unsigned left=0; }; // left: chosen items that are still there
// flags: the FOF_ flags of the delete; FOF_SILENT is always added.
inline Result run(HWND owner,const std::vector<std::wstring>& paths,DWORD flags,const Step& step) {
    Result r; const HRESULT init=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE); IFileOperation* work=nullptr;
    HRESULT hr=CoCreateInstance(__uuidof(FileOperation),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&work));
    if (SUCCEEDED(hr)) {
        hr=work->SetOperationFlags(flags|FOF_SILENT); if (SUCCEEDED(hr)) hr=work->SetOwnerWindow(owner);
        Sink sink(step,paths); DWORD cookie=0; if (SUCCEEDED(hr)) hr=work->Advise(&sink,&cookie);
        const bool advised=SUCCEEDED(hr);
        // One missing item fails the whole request, as before: nothing has been deleted at that point.
        for (size_t i=0;i<paths.size() && SUCCEEDED(hr);++i) { IShellItem* item=nullptr; hr=SHCreateItemFromParsingName(paths[i].c_str(),nullptr,IID_PPV_ARGS(&item)); if (SUCCEEDED(hr)) { hr=work->DeleteItem(item,nullptr); item->Release(); } }
        if (SUCCEEDED(hr)) { hr=work->PerformOperations(); BOOL aborted=FALSE; /* a stop before the first item is reported as success */ r.stopped=sink.stopped || hr==HRESULT_FROM_WIN32(ERROR_CANCELLED) || (SUCCEEDED(work->GetAnyOperationsAborted(&aborted)) && aborted); if (SUCCEEDED(hr)) hr=sink.failure;
            // Windows is silent about a locked file inside a folder, so look.
            for (const auto& p:paths) { if (GetFileAttributesW(p.c_str())!=INVALID_FILE_ATTRIBUTES) { ++r.left; continue; } const DWORD e=GetLastError(); if (e!=ERROR_FILE_NOT_FOUND && e!=ERROR_PATH_NOT_FOUND) ++r.left; }
            if (!r.left) { r.stopped=false; hr=S_OK; } // stopped too late: everything is deleted
        }
        if (advised) work->Unadvise(cookie); work->Release();
    }
    r.error=hr; if (SUCCEEDED(init)) CoUninitialize(); return r;
}
}
