#pragma once
#include "shell_integration.hpp"
#include <string>
#include <vector>
enum class ToolMode { Search, Streams, Profiles, Shadows, Delete, Compare, Checksums };
struct ToolAction {
    ShellPaths files;
    wchar_t* destination;
    wchar_t* navigate;
    Job* copyJob; // Compare folders: reviewed transfer with explicit relative destinations
    unsigned deleted,failed; ULONGLONG deletedBytes; bool stopped; // what a permanent delete did
};
// Delete starts at once (Fixmere Files has asked). Its progress window shows when it takes longer, and stays open only for items that could not be deleted.
ToolAction ShowToolkit(HWND owner,ToolMode mode,const wchar_t* source,const wchar_t* destination,const ShellPaths* selection=nullptr);
void FreeToolAction(ToolAction& action);
void RememberCompletedJob(const Job* job);
Job* RepeatCompletedJob(unsigned id);
void FreeCompletedJobs();
bool TestToolOperations(const wchar_t* root);
bool TestCompareCopy(const wchar_t* root);
bool IsShadowPath(const wchar_t* path);


Job* PrepareFileJob(const ShellPaths& files,const wchar_t* destination,bool moving,bool verify,int policy,const wchar_t* relativeRoot=nullptr);
unsigned CompletedJobCount();
unsigned CompletedJobRevision(); // changes with every finished transfer
// A finished transfer for the history screen. failures belongs to the history: use it before the next transfer ends.
struct CompletedTransfer {
    unsigned id=0,items=0,copied=0,skipped=0,errors=0,moved=0; bool canceled=false,moving=false,verified=false,disconnected=false,repeatable=false,incomplete=false;
    unsigned long long bytes=0; unsigned long milliseconds=0; FILETIME ended={}; const FailedItem* failures=nullptr;
    std::wstring name,source,destination,log; // name: the one item, empty when there were several
};
std::vector<CompletedTransfer> CompletedTransfers();
bool TestToolLayouts();
