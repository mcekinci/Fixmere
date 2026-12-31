#pragma once
// Finds an offline Windows by itself: every connected disk's \Windows folder other than the running Windows, with the registry
// file a tool needs (SAM for accounts, SOFTWARE for keys and the registry). People choose a Windows, never a file: one found is
// used as it is, several are offered as choices, and "Another location" picks a Windows folder (or its drive). Nothing is written.
#include "ui_choice.hpp"
#include "offline_windows.hpp"
#include <commdlg.h>
#include <filesystem>
#include <shlobj.h>
#include <string>
#include <vector>
#pragma comment(lib,"comdlg32.lib")
#pragma comment(lib,"shell32.lib")
namespace hive_chooser {
struct Found {std::wstring windows,hive,label;};
// "D:\Windows  ·  last used 2026-11-10 14:02", so two installations can be told apart.
inline std::wstring labelFor(const std::wstring& windows,const std::wstring& file){WIN32_FILE_ATTRIBUTE_DATA a{};const auto when=GetFileAttributesExW(file.c_str(),GetFileExInfoStandard,&a)?offline_windows::stamp(a.ftLastWriteTime):std::wstring();
 return windows+(when.empty()?L"":L"  \x00B7  last used "+when);}
inline bool isFile(const std::wstring& p){const DWORD a=GetFileAttributesW(p.c_str());return a!=INVALID_FILE_ATTRIBUTES&&!(a&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));}
inline std::vector<Found> find(const wchar_t* hive){
 std::vector<Found> out;wchar_t running[MAX_PATH]{};GetWindowsDirectoryW(running,MAX_PATH);
 DWORD previous=0;SetThreadErrorMode(SEM_FAILCRITICALERRORS,&previous); // an empty card reader stays quiet instead of asking for a disk
 const DWORD mask=GetLogicalDrives();
 for(int i=0;i<26;++i){if(!(mask&(1u<<i)))continue;const wchar_t root[]={wchar_t(L'A'+i),L':',L'\\',0};const UINT type=GetDriveTypeW(root);if(type!=DRIVE_FIXED&&type!=DRIVE_REMOVABLE)continue;
  const std::wstring windows=std::wstring(root)+L"Windows";if(!_wcsicmp(windows.c_str(),running))continue;
  const auto path=windows+L"\\System32\\config\\"+hive;if(isFile(path))out.push_back({windows,path,labelFor(windows,path)});}
 SetThreadErrorMode(previous,nullptr);return out;}
// The Windows in a folder someone picked: the Windows folder itself, the drive it is on, or its System32\config folder.
inline bool fromFolder(const std::wstring& folder,const wchar_t* hive,Found& found){
 std::wstring base=folder;while(base.size()>3&&(base.back()==L'\\'||base.back()==L'/'))base.pop_back();const std::wstring slash=base.back()==L'\\'?L"":L"\\";
 for(const auto& windows:{base,base+slash+L"Windows"}){const auto path=windows+L"\\System32\\config\\"+hive;if(isFile(path)){found={windows,path,labelFor(windows,path)};return true;}}
 const auto direct=base+slash+hive;if(isFile(direct)){found={base,direct,labelFor(base,direct)};return true;}return false;}
// Fixmere PE has no working shell folder dialog (the file dialog class is missing; the older dialog closes at once or shows
// an empty tree), so there the choice is a menu of each ready drive and its Windows folder. The path box still takes any path.
struct DriveChoice {std::wstring path,label;};
inline std::vector<DriveChoice> driveChoices(){
 std::vector<DriveChoice> choices;const DWORD drives=GetLogicalDrives();DWORD previousMode=0;SetThreadErrorMode(SEM_FAILCRITICALERRORS,&previousMode);
 for(wchar_t letter=L'A';letter<=L'Z';++letter){
  if(!(drives&(1u<<(letter-L'A'))))continue;const std::wstring root{letter,L':',L'\\'};const UINT type=GetDriveTypeW(root.c_str());
  wchar_t label[MAX_PATH+1]{};if((type!=DRIVE_FIXED&&type!=DRIVE_REMOVABLE)||!GetVolumeInformationW(root.c_str(),label,MAX_PATH+1,nullptr,nullptr,nullptr,nullptr,0))continue;
  choices.push_back({root,root+(label[0]?L"  ("+std::wstring(label)+L")":L"")});
  const auto windows=root+L"Windows";if(GetFileAttributesW((windows+L"\\System32").c_str())!=INVALID_FILE_ATTRIBUTES)choices.push_back({windows,windows});
 }
 SetThreadErrorMode(previousMode,nullptr);return choices;}
inline bool pickDrive(HWND owner,std::wstring& folder){
 HMENU menu=CreatePopupMenu();if(!menu)return false;const auto choices=driveChoices();
 for(size_t i=0;i<choices.size();++i)AppendMenuW(menu,MF_STRING,UINT(i+1),choices[i].label.c_str());
 if(choices.empty())AppendMenuW(menu,MF_STRING|MF_GRAYED,0,L"No drive is ready. Type the path in the box.");
 POINT at{};GetCursorPos(&at);const UINT pick=UINT(TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,at.x,at.y,0,owner,nullptr));DestroyMenu(menu);
 if(!pick||pick>choices.size())return false;folder=choices[pick-1].path;return true;}
inline bool pickFolderPath(HWND owner,const wchar_t* title,std::wstring& folder){
 struct Input {const wchar_t* title;std::wstring& folder;} input{title,folder};
 struct Template {DLGTEMPLATE dialog;WORD menu=0,type=0,title=0;};
 alignas(DWORD) Template form{};
 form.dialog.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER;
 form.dialog.cx=285;form.dialog.cy=64;
 return DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&form.dialog,owner,
  [](HWND dialog,UINT message,WPARAM value,LPARAM data)->INT_PTR{
   constexpr int Path=100,Hint=101;
   if(message==WM_INITDIALOG){
    const auto state=reinterpret_cast<Input*>(data);
    SetWindowLongPtrW(dialog,DWLP_USER,data);
    SetWindowTextW(dialog,state->title);
    const auto instance=GetModuleHandleW(nullptr);
    const auto control=[&](const wchar_t* kind,const wchar_t* label,DWORD style,int id,RECT area){
     MapDialogRect(dialog,&area);
     HWND item=CreateWindowExW(0,kind,label,WS_CHILD|WS_VISIBLE|style,area.left,area.top,
      area.right-area.left,area.bottom-area.top,dialog,reinterpret_cast<HMENU>(INT_PTR(id)),instance,nullptr);
     SendMessageW(item,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),FALSE);
     return item;
    };
    control(L"STATIC",L"Enter the full path to the folder.",0,Hint,{7,6,278,16});
    const HWND edit=control(L"EDIT",state->folder.c_str(),WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL,Path,{7,18,278,32});
    control(L"BUTTON",L"Select",WS_TABSTOP|BS_DEFPUSHBUTTON,IDOK,{168,42,221,57});
    control(L"BUTTON",L"Cancel",WS_TABSTOP,IDCANCEL,{225,42,278,57});
    SendMessageW(dialog,DM_SETDEFID,IDOK,0);
    SendMessageW(edit,EM_SETSEL,WPARAM(state->folder.size()),LPARAM(state->folder.size()));
    return TRUE;
   }
   if(message==WM_COMMAND&&LOWORD(value)==IDOK){
    wchar_t path[32768]{};
    GetDlgItemTextW(dialog,Path,path,_countof(path));
    const bool fullPath=std::filesystem::path(path).is_absolute();
    const DWORD attributes=fullPath?GetFileAttributesW(path):INVALID_FILE_ATTRIBUTES;
    if(attributes==INVALID_FILE_ATTRIBUTES||!(attributes&FILE_ATTRIBUTE_DIRECTORY)){
     const DWORD error=fullPath&&attributes==INVALID_FILE_ATTRIBUTES?GetLastError():ERROR_SUCCESS;
     SetDlgItemTextW(dialog,Hint,error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND?
      L"The folder was not found. Check the path.":L"Enter the full path to an accessible folder.");
     SetFocus(GetDlgItem(dialog,Path));return TRUE;
    }
    reinterpret_cast<Input*>(GetWindowLongPtrW(dialog,DWLP_USER))->folder=path;
    EndDialog(dialog,IDOK);return TRUE;
   }
   if(message==WM_CLOSE||(message==WM_COMMAND&&LOWORD(value)==IDCANCEL)){EndDialog(dialog,IDCANCEL);return TRUE;}
   return FALSE;
  },reinterpret_cast<LPARAM>(&input))==IDOK;
}
// Picks a folder with the file dialog (COM is started here; Home's tools run without it) or, where that dialog is missing (Fixmere PE), from the drive menu.
inline bool pickFolder(HWND owner,const wchar_t* title,std::wstring& folder,bool allowSubfolder=false){
 const HRESULT com=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);bool picked=false,ran=false;
 IFileOpenDialog* dialog=nullptr;
 if(SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))){DWORD options=0;dialog->GetOptions(&options);dialog->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_DONTADDTORECENT);dialog->SetTitle(title);
  const HRESULT shown=dialog->Show(owner);ran=SUCCEEDED(shown)||shown==HRESULT_FROM_WIN32(ERROR_CANCELLED);
  if(SUCCEEDED(shown)){IShellItem* item=nullptr;if(SUCCEEDED(dialog->GetResult(&item))){PWSTR name=nullptr;if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&name))){folder=name;CoTaskMemFree(name);picked=true;}item->Release();}}dialog->Release();}
 if(!ran)picked=pickDrive(owner,folder)&&(!allowSubfolder||pickFolderPath(owner,title,folder));
 if(SUCCEEDED(com))CoUninitialize();return picked;}
inline bool pickWindows(HWND owner,const wchar_t* hive,Found& found){
 std::wstring folder;if(!pickFolder(owner,L"Choose the Windows folder (for example D:\\Windows) or the drive it is on",folder))return false;
 if(fromFolder(folder,hive,found))return true;
 ui::notify(owner,L"Fixmere",L"No Windows was found there.",(L"Choose the Windows folder of the installation, for example D:\\Windows, or the drive it is on.\n\nChosen: "+folder).c_str());return false;}
// windows (optional) receives the chosen Windows folder. always: ask also when only one is found, so another location can be picked.
inline bool choose(HWND owner,const wchar_t* title,const wchar_t* hive,std::wstring& path,std::wstring* windows=nullptr,bool always=false){
 const auto found=find(hive);
 if(found.size()==1&&!always){path=found[0].hive;if(windows)*windows=found[0].windows;return true;}
 std::vector<TASKDIALOG_BUTTON> buttons;for(size_t i=0;i<found.size()&&i<20;++i)buttons.push_back({int(1000+i),found[i].label.c_str()});
 constexpr int Other=999;buttons.push_back({Other,L"Another location\nChoose its Windows folder, for example on a mounted image."});
 const wchar_t* content=found.empty()?L"No other Windows was found on the connected disks. Connect its disk and open this again, or choose its Windows folder.":L"These Windows installations are on the connected disks. Choose one.";
 TASKDIALOGCONFIG c{sizeof(c)};c.hwndParent=owner;c.dwFlags=TDF_USE_COMMAND_LINKS|TDF_ALLOW_DIALOG_CANCELLATION|TDF_SIZE_TO_CONTENT;c.dwCommonButtons=TDCBF_CANCEL_BUTTON;
 c.pszWindowTitle=L"Fixmere";c.pszMainInstruction=title;c.pszContent=content;c.cButtons=UINT(buttons.size());c.pButtons=buttons.data();c.nDefaultButton=found.empty()?Other:1000;
 ui::ChoiceLook look;for(const auto& b:buttons)look.cards.push_back({b.nButtonID,b.nButtonID==Other?wchar_t(0xE8B7):wchar_t(0xEDA2)});
 const int pressed=ui::askChoice(c,look);
 if(pressed>=1000&&size_t(pressed-1000)<found.size()){path=found[size_t(pressed-1000)].hive;if(windows)*windows=found[size_t(pressed-1000)].windows;return true;}
 Found picked;if(pressed!=Other||!pickWindows(owner,hive,picked))return false;path=picked.hive;if(windows)*windows=picked.windows;return true;}
}
