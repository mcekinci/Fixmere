#pragma once
#include "../../resources/build_version.hpp"
#if defined(_M_ARM64) || defined(__aarch64__)
#define FIXMERE_ARCH_LABEL L"ARM64"
#elif defined(_WIN64)
#define FIXMERE_ARCH_LABEL L"x64"
#else
#define FIXMERE_ARCH_LABEL L"x86 (32-bit)"
#endif
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>

constexpr unsigned PATH_LIMIT = 32768;
constexpr unsigned BUFFER_SIZE = 1<<20;
constexpr DWORD ERROR_STREAMS_NOT_KEPT = 0x20000001; // our own code (bit 29 is never used by Windows); ErrorText has its words
constexpr unsigned DISK_ALIGNMENT = 4096; // direct reads need whole sectors
#include "cloud_files.hpp"
constexpr UINT WM_JOB_UPDATE = WM_APP + 11;
constexpr UINT WM_JOB_CONFLICT = WM_APP + 12;
constexpr UINT WM_JOB_REVIEW = WM_APP + 13;
constexpr UINT WM_SIZE_BATCH = WM_APP + 14;
constexpr UINT WM_JOB_FINISHED = WM_APP + 15;
enum class ConflictChoice { SkipAll, OverwriteAll, KeepBoth, Cancel, UpdateNewer, RenameOld };
struct ConflictRequest {
    HANDLE answered;
    const wchar_t* source;
    const wchar_t* destination;
    ConflictChoice choice;
};

void* Allocate(SIZE_T bytes);
void Release(void* pointer);
unsigned Length(const wchar_t* text);
wchar_t* Duplicate(const wchar_t* text);
bool CopyText(wchar_t* destination, unsigned capacity, const wchar_t* source);
bool Equal(const wchar_t* a, const wchar_t* b);
bool Within(const wchar_t* candidate, const wchar_t* parent);
wchar_t* Join(const wchar_t* parent, const wchar_t* child);
const wchar_t* Leaf(const wchar_t* path);
wchar_t* CanonicalDirectory(const wchar_t* path, HANDLE* pinned = nullptr);
bool IsSafeName(const wchar_t* name);
bool DeleteOpened(HANDLE handle);
DWORD PrepareSafeRemoval(wchar_t letter);
void Number(wchar_t* out, unsigned capacity, ULONGLONG value);
void SizeText(wchar_t* out, unsigned capacity, ULONGLONG value);
void ErrorText(DWORD error, wchar_t* out, unsigned capacity);

struct FailedItem {
    wchar_t* source;
    wchar_t* destination;
    DWORD error;
    bool fromMove;
    FailedItem* next;
};
void FreeFailures(FailedItem* first);
bool MergeFailures(FailedItem*& first,FailedItem*& incoming);
unsigned CountFailures(const FailedItem* first);
struct Task {
    wchar_t* source;
    wchar_t* destination;
    Task* next;
    FailedItem* retryItem;
    bool attempted, recovered;
};

struct SmallBatch;
struct FailureIndex;
struct TransferManifest;
struct CopyExtras;
struct Leftover { Leftover* next; wchar_t path[1]; };
struct Job {
    unsigned id;
    Task* first;
    Task* last;
    FailedItem* failures;
    const wchar_t* failureSource;
    const wchar_t* failureDestination;
    bool retryAllowed, committed, queueIncomplete, isRetry, compareCopy;
    DWORD lastFailure;
    wchar_t* sourceLabel;
    wchar_t* destinationLabel;
    HWND window;
    HANDLE pauseEvent;
    HANDLE thread;
    HANDLE log;
    volatile LONG canceled;
    DWORD storageMask;
    bool storageDisconnected;
    bool verify;
    bool moving;
    bool recoveryCopy;
    bool listingIncomplete;
    unsigned moved;
    DWORD clipboardSequence;
    bool replace;
    bool askOnConflict;
    ConflictChoice conflictChoice;
    bool logFailed;
    bool testCancelOnProgress;
    bool preflight, scanning, reviewAccepted;
    HANDLE reviewEvent;
    volatile LONG counted;              // the scan is over: the totals no longer change
    HANDLE turn;                        // of a transfer that waits: set when the ones before it have finished
    ULONGLONG plannedFiles, plannedDirectories, plannedBytes, collisions, scanSkipped, scanErrors;
    unsigned copied;
    unsigned skipped;
    unsigned errors;
    unsigned directories;
    DWORD lastUpdate;
    ULONGLONG currentDone;
    ULONGLONG currentSize;
    ULONGLONG completedBytes, skippedBytes;
    ULONGLONG partBytes;                // of the file being copied, until it is in completedBytes
    ULONGLONG comparedBytes;            // read from each side by the checks, for the self-test
    unsigned zoneLost;                  // files whose "downloaded" mark the target cannot store
    unsigned extraDataLost;             // copied files with other extra data (named streams) that the target cannot store
    unsigned scanQueries;               // attribute questions asked by ScanJob
    DWORD copyStarted, pausedMilliseconds;
    wchar_t current[1024];
    wchar_t logPath[PATH_LIMIT];
    BYTE* bufferA;
    BYTE* bufferB;
    HANDLE destinationPin;
    const wchar_t* filter;              // Category patterns ("*.pdf;*.doc"); null copies every file.
    ULONGLONG oversized, filtered;
    wchar_t confirmVolume[64];          // the volume now written to, as \\?\Volume{...}; empty on a network
    const wchar_t* confirmPath;         // the first target on it, for the log
    bool confirmAtEnd;                  // copies only: that volume is confirmed once, after its last file, instead of file by file
    bool confirmPending;                // and it holds copies that still wait for this
    bool notConfirmed;                  // that confirmation failed: the copies may not survive a power cut
    bool acrossFolders;                 // no moving heads on either side: small files of several folders are copied together
    SmallBatch* batch;
    TransferManifest* manifest;        // preflight snapshot, reconciled when the transfer ends
    bool manifestIncomplete, manifestScanIncomplete;
    CopyExtras* extras;                 // copies only: what the links lead to, and snapshots for locked files
    FailureIndex* failureIndex;         // finds a failed item again without walking the list
    Leftover* volatile leftovers;       // temporary files that could not be deleted; tried once more at the end
    volatile LONG fileConfirmations;    // files confirmed one by one, for the self-test
    ULONGLONG readsFrom,writesTo,slowDrives; // one bit per physical disk, known after the scan; slowDrives: those that lose time with two readers
};

struct JobUpdate {
    unsigned jobId;
    unsigned copied, skipped, errors, directories;
    unsigned percent;
    bool finished, canceled, logFailed;
    bool scanning;
    ULONGLONG plannedFiles, plannedBytes, collisions;
    ULONGLONG completedBytes, skippedBytes;
    DWORD activeMilliseconds;
    wchar_t current[1024];
};

Job* NewJob();
void FreeJob(Job* job);
bool AddTask(Job* job, const wchar_t* source, const wchar_t* destination);
bool Continue(Job* job);
bool CompareFiles(Job* job, const wchar_t* source, const wchar_t* destination);
bool CopyNode(Job* job, const wchar_t* source, const wchar_t* destination, unsigned depth = 0);
void Log(Job* job, const wchar_t* action, const wchar_t* path, DWORD error = 0);
void Notify(Job* job, bool finished = false);
DWORD WINAPI RunJob(void* parameter);
bool OpenJobLog(Job* job);
bool HasFailure(const FailedItem* list,const FailedItem& item);
Job* PrepareFailureRetry(FailedItem* failures,bool verify,const FailedItem* only=nullptr); // only: just the queued failures that are in this list too
bool ScanJob(Job* job);
bool ShareDrive(const Job* a,const Job* b); // side by side they would slow each other down, or it is not known
bool TouchSameFiles(const Job* a,const Job* b); // one needs or changes what the other copies, so they must run one after another
extern DWORD UpdateInterval; // milliseconds between two progress messages; the self-test wants them all
extern void (*AfterCommit)(const wchar_t* path); // self-test only: another program touches the copy before the original is deleted
extern bool (*ConfirmVolume)(const wchar_t* volume,bool ask); // the self-test replaces it to act as a drive that fails or refuses
extern bool (*RootOpens)(const wchar_t* root); // the self-test replaces it to act as a share or drive that is gone
extern bool ReadOpenFiles; // self-test only: false keeps files that other programs have open out of reach
extern bool HoldCheckedCopy; // self-test only: false acts as a drive that cannot rename an open file
extern bool (*TargetKeepsStreams)(const wchar_t* path); // the self-test replaces it to act as a FAT32 or exFAT target
int RunSelfTests();
void ReportSelfTestDetail(const wchar_t* text);
bool TestCompletionOwnership();
bool TestTransferQueue();
bool TestSideBySide();
bool TestCommandAndDriveSorting();
bool TestFileMenus();
bool TestListCues();
bool TestSizeLookupAndWait();
bool TestTransferCardText();
bool TestStatusMessages();
bool TestFileDates(const wchar_t* root);
wchar_t* ParentPath(const wchar_t* path);
wchar_t* DriveLetterPath(const wchar_t* path); // \\?\Volume{...}\x as C:\x when the volume has a letter; a copy either way
bool QueryFileAccess(const wchar_t* path,DWORD& allowed);
struct ReviewedRename {
    wchar_t* directory;
    wchar_t* path;
    HANDLE parentPin;
    BY_HANDLE_FILE_INFORMATION identity;
};
bool PrepareReviewedRename(const wchar_t* path,ReviewedRename& target);
bool ApplyReviewedRename(const ReviewedRename& target,const wchar_t* name);
void FreeReviewedRename(ReviewedRename& target);
bool RenameMany(const wchar_t* directory,unsigned count,const wchar_t* const* from,const wchar_t* const* to,ReviewedRename* reviewed);
struct ToolAction;
int RunApplication(ToolAction* startup=nullptr);
HIMAGELIST BuildFileIcons(unsigned size);
bool TestNativeIcons();
bool TestNativeFolderTree(const wchar_t* fixtureRoot);
bool TestNativeStorageEvents();
bool TestNativeFolderTabs(const wchar_t* fixtureRoot);
bool TestNativeTransferReview();
bool TestConflictWindow(const wchar_t* newer,const wchar_t* older);
bool TestDetailWindows();
bool TestSavedWorkspaceLayout(const wchar_t* fixtureRoot);
bool TestTransferCompletionPolicies(const wchar_t* fixtureRoot);

enum class FolderSizeState : unsigned { Pending, Complete, Partial, NotScanned };
struct SizeItem { wchar_t name[260]; SizeItem* next; };
struct SizeRequest { unsigned pane; LONG generation; wchar_t* root; SizeItem* first; bool canonical; };
struct SizeResult { wchar_t name[260]; ULONGLONG bytes; FolderSizeState state; };
struct SizeBatch { unsigned pane; LONG generation; unsigned count; bool finished; SizeResult results[32]; };
bool StartSizeService(HWND window);
void SubmitSizeRequest(SizeRequest* request);
void CancelSizeScan(unsigned pane);
void GentleSizeScans(bool gentle);
void HoldSizeScans(bool hold);
void StopSizeService();
bool SizeServiceStopped();
bool SizeServiceIdle();
bool SizeScanFinished(unsigned pane,LONG generation);
void FreeSizeRequest(SizeRequest* request);
bool TestFolderSizes(const wchar_t* fixtureRoot);
