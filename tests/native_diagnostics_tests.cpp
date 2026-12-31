#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../src/window_identifier.hpp"
#include "../src/network_drives.hpp"
#include "../src/product_keys.hpp"
#include "../src/pe_keyboard.hpp"
#include <cassert>
#include <cstdio>

static DWORD observedFlags=0;
static unsigned calls=0;
static int keyboardChoice=IDCANCEL,appliedLayout=-1;
static HRESULT WINAPI keyboardDialog(const TASKDIALOGCONFIG* dialog,int* button,int* radio,BOOL*){
 if(radio){
  assert(dialog->cRadioButtons==3&&dialog->nDefaultRadioButton==111&&dialog->nDefaultButton==IDCANCEL);
  *button=keyboardChoice;*radio=112;
 }else *button=IDOK;
 return S_OK;
}
static DWORD applyKeyboardFixture(int selected){appliedLayout=selected;return ERROR_SUCCESS;}
static LSTATUS WINAPI offlineKeyFixture(HKEY key,LPCWSTR path,LPCWSTR name,DWORD flags,LPDWORD,PVOID data,LPDWORD bytes){
 assert(key==reinterpret_cast<HKEY>(1)&&!wcscmp(path,product_keys::offlineVersion)&&!wcscmp(name,L"DigitalProductId"));
 assert(flags==RRF_RT_REG_BINARY&&*bytes>=67);
 memset(data,0,67);static_cast<BYTE*>(data)[52]=1;*bytes=67;
 return ERROR_SUCCESS;
}
static DWORD WINAPI addFixture(HWND,LPNETRESOURCEW resource,LPCWSTR password,LPCWSTR user,DWORD flags){
 ++calls;observedFlags=flags;
 assert(!password&&!user&&resource->dwType==RESOURCETYPE_DISK);
 assert(!wcscmp(resource->lpLocalName,L"Z:")&&!wcscmp(resource->lpRemoteName,L"\\\\fixture\\share"));
 return ERROR_SESSION_CREDENTIAL_CONFLICT;
}
#pragma comment(lib,"oleacc.lib")
static int heard=0;static HWND listened=nullptr;static void CALLBACK onLive(HWINEVENTHOOK,DWORD,HWND h,LONG,LONG,DWORD,DWORD){if(h==listened)++heard;}
static std::wstring spoken(HWND h){IAccessible* a=nullptr;VARIANT self{};self.vt=VT_I4;BSTR s=nullptr;if(FAILED(AccessibleObjectFromWindow(h,DWORD(OBJID_CLIENT),IID_IAccessible,reinterpret_cast<void**>(&a))))return {};a->get_accName(self,&s);a->Release();std::wstring out=s?s:L"";SysFreeString(s);return out;}
static void pumpFor(int& flag){MSG m{};for(int i=0;i<60;++i){while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}if(flag)return;Sleep(5);}}
int main(){
 HWND target=CreateWindowW(L"STATIC",L"Fixture\r\nTitle Ω",WS_POPUP,0,0,320,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
 assert(target&&!IsWindowVisible(target));
 assert(window_identifier::snapshot(target,target,{}).empty());
 const auto details=window_identifier::snapshot(target,nullptr,{-7,31});
 wchar_t windowClass[256]{};
 assert(GetClassNameW(target,windowClass,_countof(windowClass)));
 assert(details.find(L"Fixture  Title Ω")!=details.npos&&details.find(std::wstring(L"Class  ")+windowClass)!=details.npos);
 assert(details.find(L"Cursor  -7, 31")!=details.npos&&details.find(L"Process ID  "+std::to_wstring(GetCurrentProcessId()))!=details.npos);
 assert(details.find(L"Image path  Unavailable")==details.npos);
 HWND child=CreateWindowW(L"STATIC",L"",WS_CHILD,0,0,10,10,target,nullptr,GetModuleHandleW(nullptr),nullptr);
 assert(child&&window_identifier::snapshot(child,nullptr,{}).find(L"In window  Fixture  Title Ω")!=std::wstring::npos);
 assert(details.find(L"In window")==details.npos);
 DestroyWindow(target);
 assert(window_identifier::snapshot(target,nullptr,{}).empty());
 assert(network_drives::validShare(L"\\\\fixture\\share\\folder"));
 for(auto bad:{L"C:\\folder",L"\\\\fixture",L"\\\\fixture\\",L"\\\\?\\UNC\\host\\share",L"\\\\fixture\\share\\..\\folder"})
  assert(!network_drives::validShare(bad));
 assert(network_drives::connect(nullptr,L"C",L"\\\\fixture\\share",false,false,addFixture)==ERROR_INVALID_PARAMETER&&calls==0);
 assert(network_drives::connect(nullptr,L"Z:",L"\\\\fixture\\share",false,false,addFixture)==ERROR_SESSION_CREDENTIAL_CONFLICT&&calls==1);
 assert(observedFlags==(CONNECT_INTERACTIVE|CONNECT_TEMPORARY));
 assert(network_drives::connect(nullptr,L"Z:",L"\\\\fixture\\share",true,true,addFixture)==ERROR_SESSION_CREDENTIAL_CONFLICT&&calls==2);
 assert(observedFlags==(CONNECT_INTERACTIVE|CONNECT_UPDATE_PROFILE|CONNECT_PROMPT));
 assert(network_drives::message(ERROR_NETWORK_UNREACHABLE,L"Connect").find(L"not connected to a network")!=std::wstring::npos);
 assert(network_drives::message(network_drives::explorerMissing,L"Connect").find(L"File Explorer")!=std::wstring::npos);
 assert(network_drives::message(4321,L"Connect")==L"Connect failed (Windows error 4321).");
 {using namespace network_drives;std::vector<Mapping> maps{{L"Y:",L"\\\\fixture\\other",true},{L"Z:",L"\\\\fixture\\share",true}};
  const auto look=[](const std::wstring& letter,std::wstring& share){if(letter!=L"Z:")return DWORD(ERROR_NOT_CONNECTED);share=L"\\\\FIXTURE\\share";return DWORD(NO_ERROR);};
  markExplorer(maps,look);assert(!maps[0].explorer&&maps[1].explorer&&label(maps[0]).find(L"(saved, disconnected)")!=std::wstring::npos&&label(maps[1]).find(L"(connected in File Explorer)")!=std::wstring::npos);
  std::wstring repeated;const auto repeat=[&](const std::wstring& letter,const std::wstring& share){repeated=letter+share;return true;};
  assert(mirrorBrowsed(26,look,repeat)==NO_ERROR&&repeated==L"Z:\\\\FIXTURE\\share");
  assert(mirrorBrowsed(25,look,repeat)==explorerMissing&&mirrorBrowsed(0,look,repeat)==NO_ERROR&&mirrorBrowsed(26,look,[](const std::wstring&,const std::wstring&){return false;})==explorerMissing);
  assert(message(NO_ERROR,L"Connect")==L"The drive is connected."&&message(NO_ERROR,L"Disconnect")==L"The drive is disconnected."&&message(NO_ERROR,L"Refresh").find(L"Mappings")==0);}
 { // An operation disables every control; afterwards the keyboard is back where it was, and the result is announced.
  using namespace network_drives;HWND w=CreateWindowW(L"STATIC",L"Drives fixture",WS_POPUP|WS_VISIBLE,-20000,0,300,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);ui::init(w);State state;
  const auto make=[&](const wchar_t* type,DWORD style){return CreateWindowW(type,L"",WS_CHILD|WS_VISIBLE|style,0,0,10,10,w,nullptr,nullptr,nullptr);};
  state.status=make(L"STATIC",0);state.empty=make(L"STATIC",0);state.share=make(L"EDIT",WS_TABSTOP);state.map=ui::button(w,L"Connect",1);state.browse=ui::button(w,L"Choose",2);state.list=make(L"LISTBOX",WS_TABSTOP);state.refresh=ui::button(w,L"Refresh",3);state.disconnect=ui::button(w,L"Disconnect",4);
  SetActiveWindow(w);const auto hook=SetWinEventHook(0x8019,0x8019,nullptr,onLive,GetCurrentProcessId(),0,WINEVENT_OUTOFCONTEXT);listened=state.status;
  const auto operation=[&](HWND from,DWORD error){SetActiveWindow(w);SetFocus(from);assert(GetFocus()==from);std::promise<Reply> done;state.pending=done.get_future();state.focus=GetFocus();enable(state);int none=0;pumpFor(none);assert(!GetFocus()||GetFocus()==w); /* w: a window of another program was in front for a moment */SetActiveWindow(w);
   done.set_value({error,{}});heard=0;finish(w,state);pumpFor(heard);assert(heard==1&&spoken(state.status)==message(error,state.action));};
  operation(state.map,NO_ERROR);assert(GetFocus()==state.map);operation(state.share,ERROR_BAD_NETPATH);assert(GetFocus()==state.share);
  ShowWindow(state.list,SW_SHOWNA);operation(state.list,NO_ERROR);assert(GetFocus()&&IsWindowEnabled(GetFocus())); // the empty list is hidden: the next control gets it
  UnhookWinEvent(hook);DestroyWindow(w);}
 const network_drives::Mapping saved{L"Z:",L"\\\\fixture\\share",true};
 unsigned cancellations=0;
 auto cancel=[&](LPCWSTR letter,DWORD flags,BOOL force){
  ++cancellations;assert(!wcscmp(letter,L"Z:")&&flags==CONNECT_UPDATE_PROFILE&&!force);return DWORD(NO_ERROR);
 };
 assert(network_drives::disconnect(saved,[&]{return std::vector<network_drives::Mapping>{saved};},cancel)==NO_ERROR);
 const auto partialCode=network_drives::disconnectBoth(saved,[&]{return std::vector<network_drives::Mapping>{saved};},
  [](LPCWSTR,DWORD,BOOL){return DWORD(NO_ERROR);},[&](const auto& mapping){assert(mapping.letter==L"Z:");return false;});
 assert(partialCode==network_drives::explorerDisconnectIncomplete);
 const auto partialDisconnect=network_drives::message(partialCode,L"Disconnect");
 assert(partialDisconnect==L"Fixmere removed its mapping. If File Explorer still shows the drive, close open files and disconnect it there.");
 assert(network_drives::disconnectBoth(saved,[&]{return std::vector<network_drives::Mapping>{saved};},
  [](LPCWSTR,DWORD,BOOL){return DWORD(ERROR_OPEN_FILES);},[](const auto&){assert(false);return false;})==ERROR_OPEN_FILES);
 assert(network_drives::disconnect(saved,[]{return std::vector<network_drives::Mapping>{{L"Z:",L"\\\\fixture\\other",true}};},cancel)==ERROR_REVISION_MISMATCH);
 assert(network_drives::disconnect(saved,[]{return std::vector<network_drives::Mapping>{{L"Z:",L"\\\\fixture\\share",false}};},cancel)==ERROR_REVISION_MISMATCH&&cancellations==1);
 {HWND host=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,300,80,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
  HWND box=CreateWindowW(L"BUTTON",L"Reconnect at sign-in",WS_CHILD|BS_AUTOCHECKBOX,0,0,240,26,host,nullptr,GetModuleHandleW(nullptr),nullptr);ui::toggle(box);
  HDC dc=GetDC(box);NMCUSTOMDRAW draw{};draw.hdr.hwndFrom=box;draw.hdr.code=NM_CUSTOMDRAW;draw.dwDrawStage=CDDS_PREPAINT;draw.hdc=dc;
  assert(network_drives::proc(host,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&draw))==CDRF_SKIPDEFAULT&&"Map Network Drive draws its switches");
  ReleaseDC(box,dc);
  network_drives::State state;
  SetWindowLongPtrW(host,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&state));
  const HWND refresh=ui::button(host,L"Refresh mappings",network_drives::Refresh);
  network_drives::proc(host,WM_COMMAND,MAKEWPARAM(network_drives::Refresh,BN_SETFOCUS),reinterpret_cast<LPARAM>(refresh));
  assert(!state.pending.valid()&&"Focus must not start a network-drive refresh");
  network_drives::proc(host,WM_COMMAND,MAKEWPARAM(network_drives::Refresh,BN_CLICKED),reinterpret_cast<LPARAM>(refresh));
  assert(state.pending.valid()&&"An explicit click starts a network-drive refresh");
  state.pending.wait();
  DestroyWindow(host);}
 product_keys::Keys keys;
 BYTE msdm[85]{};
 memcpy(msdm,"MSDM",4);msdm[4]=sizeof(msdm);msdm[44]=1;msdm[52]=29;
 constexpr char sample[]="BCDFG-HJKMP-QRTVW-XY234-6789B";
 memcpy(msdm+56,sample,29);
 BYTE checksum=0;for(BYTE byte:msdm)checksum=BYTE(checksum+byte);
 msdm[9]=BYTE(0-checksum);
 assert(product_keys::parseFirmware(msdm,sizeof(msdm),keys.firmware));
 assert(!wcscmp(keys.firmware.data(),L"BCDFG-HJKMP-QRTVW-XY234-6789B"));
 msdm[52]=30;
 assert(!product_keys::parseFirmware(msdm,sizeof(msdm),keys.firmware)&&!keys.firmware.front());
 BYTE digitalId[67]{};
 assert(!product_keys::decodeInstalled(digitalId,sizeof(digitalId),keys.installed));
 digitalId[52]=1;
 assert(product_keys::decodeInstalled(digitalId,sizeof(digitalId),keys.installed));
 assert(!wcscmp(keys.installed.data(),L"BBBBB-BBBBB-BBBBB-BBBBB-BBBBC"));
 digitalId[66]=8;
 assert(product_keys::decodeInstalled(digitalId,sizeof(digitalId),keys.installed));
 assert(!wcscmp(keys.installed.data(),L"NBBBB-BBBBB-BBBBB-BBBBB-BBBBC"));
 assert(product_keys::readInstalled(reinterpret_cast<HKEY>(1),product_keys::offlineVersion,0,keys.installed,offlineKeyFixture)==ERROR_SUCCESS);
 assert(!wcscmp(keys.installed.data(),L"BBBBB-BBBBB-BBBBB-BBBBB-BBBBC"));
 {
  product_keys::State state;
  const auto instance=GetModuleHandleW(nullptr);
  HWND host=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,320,200,nullptr,nullptr,instance,nullptr);
  assert(host);
  state.copies[1]=ui::button(host,L"Copy installed key",103);
  assert(state.copies[1]);
  wchar_t label[32]{};
  state.offlineSource=true;product_keys::display(state);
  assert(GetWindowTextW(state.copies[1],label,_countof(label))&&!wcscmp(label,L"Copy offline key"));
  state.offlineSource=false;product_keys::display(state);
  assert(GetWindowTextW(state.copies[1],label,_countof(label))&&!wcscmp(label,L"Copy installed key"));
  DestroyWindow(host);
 }
 wchar_t temp[MAX_PATH]{},input[MAX_PATH]{};
 assert(GetTempPathW(_countof(temp),temp)&&GetTempFileNameW(temp,L"wmh",0,input));
 HANDLE file=CreateFileW(input,GENERIC_WRITE,0,nullptr,TRUNCATE_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 DWORD wrote=0;constexpr char malformed[]="Fixmere synthetic invalid hive";
 assert(file!=INVALID_HANDLE_VALUE&&WriteFile(file,malformed,sizeof(malformed),&wrote,nullptr)&&wrote==sizeof(malformed));
 CloseHandle(file);
 const std::wstring log=std::wstring(input)+L".LOG1";constexpr char logBytes[]="Fixmere synthetic hive log";
 file=CreateFileW(log.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
 assert(file!=INVALID_HANDLE_VALUE&&WriteFile(file,logBytes,sizeof(logBytes),&wrote,nullptr)&&wrote==sizeof(logBytes));CloseHandle(file);
 { // a read-only copy takes the hive's logs along (Windows replays them on load); a copy for editing does not
  offline_windows::HiveCopy reading(input),editing(input,KEY_READ|KEY_WRITE);
  char copied[sizeof(logBytes)]{};file=CreateFileW((reading.copy+L".LOG1").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
  assert(file!=INVALID_HANDLE_VALUE&&ReadFile(file,copied,sizeof(copied),&wrote,nullptr)&&wrote==sizeof(copied)&&!memcmp(copied,logBytes,sizeof(copied)));CloseHandle(file);
  assert(editing.copy.empty()||GetFileAttributesW((editing.copy+L".LOG1").c_str())==INVALID_FILE_ATTRIBUTES);
 }
 assert(DeleteFileW(log.c_str()));
 {
  offline_windows::HiveCopy fixture(input);
  assert(!fixture.key&&fixture.error!=ERROR_SUCCESS&&!fixture.directory.empty());
  const auto folder=fixture.directory;
  assert(fixture.close()&&GetFileAttributesW(folder.c_str())==INVALID_FILE_ATTRIBUTES);
 }
 file=CreateFileW(input,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
 char bytes[sizeof(malformed)]{};
 assert(file!=INVALID_HANDLE_VALUE&&ReadFile(file,bytes,sizeof(bytes),&wrote,nullptr)&&wrote==sizeof(bytes)&&!memcmp(bytes,malformed,sizeof(bytes)));
 CloseHandle(file);assert(DeleteFileW(input));
 assert(pe_keyboard::preset(L"0C0C:00001009")==1&&pe_keyboard::preset(L"invalid")==-1);
 assert(pe_keyboard::command(L"X:\\Windows\\System32\\wpeutil.exe",2)==L"\"X:\\Windows\\System32\\wpeutil.exe\" SetKeyboardLayout 080A:0000080A");
 const auto nativeDialog=ui::taskDialog;ui::taskDialog=keyboardDialog;
 pe_keyboard::show(nullptr,1,false,applyKeyboardFixture);assert(appliedLayout==-1);
 pe_keyboard::show(nullptr,1,true,applyKeyboardFixture);assert(appliedLayout==-1);
 keyboardChoice=IDOK;pe_keyboard::show(nullptr,1,true,applyKeyboardFixture);assert(appliedLayout==2);
 ui::taskDialog=nativeDialog;
 std::puts("PASS window snapshot, network mapping contracts and synthetic product-key decoding; no host mappings or keys accessed");
}
