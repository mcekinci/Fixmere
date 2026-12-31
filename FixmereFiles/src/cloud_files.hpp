#pragma once
#include <windows.h>
// OneDrive and other cloud folders carry a reparse tag, but they are no links: their files are inside them.
// These calls answer like Windows does, only without the link mark on such an item. A file whose data is not on this drive keeps the mark.
inline bool CloudTag(DWORD tag) { return (tag&0xFFFF0FFFu)==0x9000001Au; }
inline DWORD PlainAttributes(HANDLE item,DWORD attributes) {
    FILE_ATTRIBUTE_TAG_INFO tag={};
    if (!(attributes&FILE_ATTRIBUTE_REPARSE_POINT) || !GetFileInformationByHandleEx(item,FileAttributeTagInfo,&tag,sizeof(tag)) || !CloudTag(tag.ReparseTag)) return attributes;
    if (!(attributes&FILE_ATTRIBUTE_DIRECTORY)) {
        const DWORD recalled=FILE_ATTRIBUTE_OFFLINE|0x00040000|0x00400000; // RECALL_ON_OPEN, RECALL_ON_DATA_ACCESS
        FILE_STANDARD_INFO size={};
        if ((attributes&recalled) || !GetFileInformationByHandleEx(item,FileStandardInfo,&size,sizeof(size)) ||
            ((attributes&FILE_ATTRIBUTE_SPARSE_FILE) && size.AllocationSize.QuadPart<size.EndOfFile.QuadPart)) return attributes;
    }
    return attributes&~static_cast<DWORD>(FILE_ATTRIBUTE_REPARSE_POINT);
}
inline BOOL OpenedInfo(HANDLE item,BY_HANDLE_FILE_INFORMATION* info) {
    if (!GetFileInformationByHandle(item,info)) return FALSE;
    info->dwFileAttributes=PlainAttributes(item,info->dwFileAttributes); return TRUE;
}
inline DWORD PathAttributes(const wchar_t* path) {
    const DWORD attributes=GetFileAttributesW(path);
    if (attributes==INVALID_FILE_ATTRIBUTES || !(attributes&FILE_ATTRIBUTE_REPARSE_POINT)) return attributes;
    HANDLE item=CreateFileW(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if (item==INVALID_HANDLE_VALUE) return attributes;
    const DWORD plain=PlainAttributes(item,attributes); CloseHandle(item); return plain;
}
// For an item from a folder listing. A file is looked at by itself, for whether its data is here.
inline DWORD FoundAttributes(const wchar_t* path,const WIN32_FIND_DATAW& found) {
    if (!(found.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) || !CloudTag(found.dwReserved0)) return found.dwFileAttributes;
    return found.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY ? found.dwFileAttributes&~static_cast<DWORD>(FILE_ATTRIBUTE_REPARSE_POINT) : PathAttributes(path);
}
// The mark that is left on a cloud file: its data is only online and nobody here can fetch it.
inline bool OnlineOnly(const wchar_t* path) {
    WIN32_FIND_DATAW found={}; HANDLE find=FindFirstFileW(path,&found); if (find==INVALID_HANDLE_VALUE) return false; FindClose(find);
    return (found.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT) && CloudTag(found.dwReserved0);
}
