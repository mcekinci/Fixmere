// A tool in the packed runtime asks .fixmere-maintenance.exe to prepare a component. That program replaces the list of
// verified files in the runtime folder, so its caller must not keep the folder held while it waits.
#include "../src/packed_runtime.hpp"
#include "../src/runtime_home.hpp"
#include <aclapi.h>
#include <cstdio>
int wmain(int argc,wchar_t** argv){
 if(argc==4&&!wcscmp(argv[1],L"--prepare-tools")){Sleep(300);return runtime_home::writeStamp(argv[3],{{L"tool",{1,2,L"digest"}}})?0:3;}
 if(argc==2&&!wcscmp(argv[1],L"--tool")){const bool first=EnsurePackedComponent(nullptr,L"prepare-tools"),again=EnsurePackedComponent(nullptr,L"prepare-tools");return first&&again?0:4;}
 if(argc==2&&!wcscmp(argv[1],L"--quit")){ // the program is asked to close while it waits: the request must still reach its message loop
  PostQuitMessage(7);const bool prepared=EnsurePackedComponent(nullptr,L"prepare-tools");MSG m{};const bool asked=PeekMessageW(&m,nullptr,0,0,PM_REMOVE)&&m.message==WM_QUIT&&m.wParam==7;
  if(asked)Sleep(1500); // the helper finishes on its own before the next check starts another one
  return !prepared&&asked?0:5;}
 wchar_t self[32768]{};GetModuleFileNameW(nullptr,self,_countof(self));
 const std::wstring me=self,base=me.substr(0,me.find_last_of(L'\\'))+L"\\packed-component-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()),home=base+L"\\Fixmere",root=home+L"\\Runtime-test";
 if(!CreateDirectoryW(base.c_str(),nullptr)){std::printf("FAIL the test folder could not be created (Windows error %lu)\n",GetLastError());return 1;} // never use, or remove, a folder that was already there
 CreateDirectoryW(home.c_str(),nullptr);
 bool ok=secure_launch::createProtectedDirectory(root);
 std::wstring folder=root;for(auto part:{L"\\Apps",L"\\Support",L"\\X64"}){folder+=part;ok=CreateDirectoryW(folder.c_str(),nullptr)&&ok;}
 const auto tool=folder+L"\\tool.exe";
 auto helper=root+L"\\.fixmere-maintenance.exe";
 ok=CopyFileW(self,tool.c_str(),TRUE)&&CopyFileW(self,helper.c_str(),TRUE)&&ok;
 BYTE administrators[SECURITY_MAX_SID_SIZE];DWORD size=sizeof(administrators); // the owner that Fixmere's own copy has
 ok=CreateWellKnownSid(WinBuiltinAdministratorsSid,nullptr,administrators,&size)&&SetNamedSecurityInfoW(helper.data(),SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,administrators,nullptr,nullptr,nullptr)==ERROR_SUCCESS&&ok;
 SetEnvironmentVariableW(L"LOCALAPPDATA",base.c_str());SetEnvironmentVariableW(L"FIXMERE_OWNER_EXE",self);SetEnvironmentVariableW(L"FIXMERE_RUNTIME_ROOT",root.c_str());SetEnvironmentVariableW(L"FIXMERE_EDITION",L"Packed");
 const auto run=[&](const wchar_t* mode){std::wstring command=L"\""+tool+L"\" "+mode;STARTUPINFOW si{sizeof(si)};PROCESS_INFORMATION pi{};DWORD code=1;
  if(ok&&CreateProcessW(tool.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi)){WaitForSingleObject(pi.hProcess,20000);GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hThread);CloseHandle(pi.hProcess);}
  return code;};
 const DWORD quit=run(L"--quit"),code=run(L"--tool");
 const bool listed=runtime_home::readStamp(root).size()==1;
 runtime_home::removeTree(base);
 std::printf("%s a tool can prepare a packed component while it waits, and the list of verified files is saved (setup %d, exit %lu, list %d)\n",!code&&listed?"PASS":"FAIL",ok,code,listed);
 std::printf("%s closing the program while it waits is not lost (exit %lu)\n",quit?"FAIL":"PASS",quit);
 return !code&&listed&&!quit?0:1;}
