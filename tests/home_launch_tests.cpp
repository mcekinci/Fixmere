#define wWinMain UnusedHomeEntry
#include "../src/fixmere_home.cpp"
#undef wWinMain
#include <filesystem>
#include <fstream>
#include <iostream>
namespace fs=std::filesystem;
std::string read(const fs::path& path){HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);if(file==INVALID_HANDLE_VALUE)return {};LARGE_INTEGER size{};if(!GetFileSizeEx(file,&size)||size.QuadPart>64*1024*1024){CloseHandle(file);return {};}std::string text(size_t(size.QuadPart),'\0');DWORD bytes=0;const bool ok=ReadFile(file,text.data(),DWORD(text.size()),&bytes,nullptr)&&bytes==text.size();CloseHandle(file);return ok?text:std::string{};}
template<class Launch> bool launched(const fs::path& marker,const std::string& expected,Launch launch){
 std::error_code error;
 fs::remove(marker,error);
 if(error){std::wcerr<<L"Could not clear fixture marker: "<<marker.filename()<<L" ("<<error.value()<<L")\n";return false;}
 noticeText.clear();
 launch();
 const auto deadline=GetTickCount64()+10000;
 while(noticeText.empty()&&GetTickCount64()<deadline){
  if(read(marker).find(expected)!=std::string::npos)return true;
  MSG message{};
  if(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageW(&message);}
  else MsgWaitForMultipleObjects(0,nullptr,FALSE,20,QS_ALLINPUT);
 }
 std::wcerr<<L"Launch fixture failed for "<<marker.filename()<<L": "<<
  (noticeText.empty()?L"no matching marker within 10 seconds":noticeText)<<L"\n";
 return false;
}
int wmain(int count,wchar_t** args){
 const bool prepare=count==3&&!wcscmp(args[2],L"--prepare");
 if(count!=2&&!prepare)return 2;const auto root=fs::path(fullPath(L"home-launch-tests.exe")).parent_path();const auto stage=root.parent_path().parent_path().parent_path();
 if(stage.filename()!=L"LaunchFixture"||read(stage/L"fixture-only.txt")!="inert tools only\n")return 2;
 const fs::path stub=args[1];if(!fs::is_regular_file(stub))return 2;
 const auto original=fs::path(fullPath(L"Fixmere.exe"));
 if(!fs::exists(original))fs::copy_file(stub,original);
 // The x64-only Fixmere PE has no 32-bit path.
 for(const auto& tool:home::tools)if(tool.command!=home::Catalog&&(sizeof(void*)==8||tool.x86)){
#ifdef _WIN64
  const auto target=fs::path(fullPath(tool.x64));
#else
  const auto target=fs::path(fullPath(tool.x86));
#endif
  fs::create_directories(target.parent_path());if(!fs::exists(target))fs::copy_file(stub,target);
 }
 for(const auto& feature:workspace::features){
#ifdef _WIN64
  const auto relative=feature.windows?nullptr:feature.x64; // Windows shortcuts run real system programs; Home --ui-test covers them through its shellRun seam
#else
  const auto relative=feature.windows?nullptr:feature.x86;
#endif
  if(relative){const fs::path target=fullPath(relative);fs::create_directories(target.parent_path());if(!fs::exists(target))fs::copy_file(stub,target);} // several entries share one tool (Fixmere Repair)
 }
 if(prepare)return 0;
 // A fixture cannot accidentally launch a real payload left in its folder.
 for(const auto& item:fs::recursive_directory_iterator(stage))if(item.is_regular_file()&&item.path().extension()==L".exe"&&item.path().filename()!=L"home-launch-tests.exe")if(read(item.path())!=read(stub))return 2;
 preview=true;ui::awareness();INITCOMMONCONTROLSEX common{sizeof(common),ICC_STANDARD_CLASSES|ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&common);WNDCLASSW cls{};cls.hInstance=GetModuleHandleW(nullptr);cls.lpszClassName=L"Fixmere.LaunchTests";cls.lpfnWndProc=proc;RegisterClassW(&cls);HWND window=CreateWindowW(cls.lpszClassName,L"Fixmere launch tests",WS_OVERLAPPEDWINDOW,20,20,700,520,nullptr,nullptr,cls.hInstance,nullptr);if(!window)return 2;preview=false;
 bool ok=home::action(113)==-1&&home::action(114)==-1&&
  !fs::exists(stage/L"Apps"/L"Recovery")&&!fs::exists(fullPath(L"..\\..\\Support\\X64\\FixmereSupport.exe"))&&
  !fs::exists(fullPath(L"..\\..\\Support\\X86\\FixmereSupport.exe"));
 int opened=0;
 for(unsigned id:{3221u,3280u,3281u,3282u})ok=blockedFeature(*workspace::find(id))&&ok;
 isPEEnvironment=[](){return true;}; // commands go to inert executables in this fixture
 for(int i=0;i<int(home::tools.size());++i){const auto& tool=home::tools[size_t(i)];if(tool.command==home::Catalog||!toolPath(i))continue;const fs::path marker=fullPath(toolPath(i))+L".launch";const auto expected=tool.command?"command="+std::to_string(tool.command)+"\n":"started\n";if(!launched(marker,expected,[&]{activate(window,i);})){DestroyWindow(window);return 1;}++opened;}
 for(const auto& feature:workspace::features){
#ifdef _WIN64
  const auto relative=feature.windows?nullptr:feature.x64; // Windows shortcuts run real system programs; Home --ui-test covers them through its shellRun seam
#else
  const auto relative=feature.windows?nullptr:feature.x86;
#endif
  if(relative){const fs::path marker=fullPath(relative)+L".launch";if(!launched(marker,"started\n",[&]{dispatchFeature(window,feature);})){DestroyWindow(window);return 1;}++opened;}
 }
 // Prove that All tools starts Fixmere Disk independently of the earlier Home launch.
 const fs::path diskMarker=fullPath(toolPath(10))+L".launch";
 if(!launched(diskMarker,"started\n",[&]{dispatchFeature(window,*workspace::find(60025));})){DestroyWindow(window);return 1;}++opened;
 const fs::path legacyMarker=fullPath(L"Fixmere.exe")+L".launch"; // the original shell must never start
 const auto registry=workspace::find(3221);
#ifdef _WIN64
 const fs::path registryMarker=fullPath(registry->x64)+L".launch";
#else
 const fs::path registryMarker=fullPath(registry->x86)+L".launch";
#endif
 if(!launched(registryMarker,"started\n",[&]{SendMessageW(window,WM_COMMAND,3221,0);})){DestroyWindow(window);return 1;}++opened;
 ok=!fs::exists(legacyMarker)&&ok;
 ok=std::none_of(std::begin(workspace::features),std::end(workspace::features),[](const auto& f){return workspace::legacyCommand(f.command);})&&ok;
 SendMessageW(window,WM_COMMAND,30,0);ok=ok&&!fs::exists(legacyMarker); // the retired Legacy workspace menu command does nothing
 ok=!start(window,fullPath(L"missing-tool.exe"))&&noticeText.find(L"blocked missing-tool.exe")!=std::wstring::npos&&ok;
 const auto disk=fs::path(fullPath(toolPath(10)));
 fs::remove(diskMarker);
 // Preserve the executable header and append a byte only after the matching file launched.
 {std::ofstream out(disk,std::ios::binary|std::ios::app);out.put('!');}
 ok=!start(window,disk.wstring())&&noticeText.find(L"blocked FixmereDisk.exe")!=std::wstring::npos&&
    !fs::exists(diskMarker)&&ok;
 dispatchFeature(window,*workspace::find(3355));ok=ok&&noticeText.find(L"not configured")!=std::wstring::npos&&!fs::exists(legacyMarker);
 DestroyWindow(window);std::cout<<(ok?"PASS":"FAIL")<<": checked CreateProcess routes ("<<opened<<"), no original-shell launch, missing-file and unavailable gates; inert executables only\n";return ok?0:1;
}
