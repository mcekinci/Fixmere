#include "process_extras.hpp"
#include <cassert>
#include <iostream>
using namespace processes_ui;
int main(){
 DWORD pid=0;std::wstring engine;
 assert(extras::parseInstance(L"pid_1234_luid_0x00000000_0x0000D1A2_phys_0_eng_3_engtype_VideoDecode",pid,engine)&&pid==1234&&engine==L"VideoDecode");
 assert(extras::parseInstance(L"pid_77_luid_0x00000000_0x0000D1A2_phys_0",pid,engine)&&pid==77&&engine.empty());
 assert(!extras::parseInstance(L"luid_0x0_pid_5",pid,engine)&&!extras::parseInstance(L"pid__luid",pid,engine)&&!extras::parseInstance(L"pid_99999999999_x",pid,engine));
 extras::Gpu gpu;extras::addEngine(gpu,L"3D",30.0);extras::addEngine(gpu,L"3D",12.0);extras::addEngine(gpu,L"VideoDecode",50.0);extras::addEngine(gpu,L"Copy",-1.0);
 {using namespace extras;assert(instanceGpu(L"pid_4_luid_0x00000001_0x00014A28_phys_0_eng_3_engtype_3D")==0x100014A28ull&&instanceGpu(L"pid_4_engtype_3D")==0);
  Reading r;r.adapters={{1,L"Intel(R) UHD Graphics",false},{2,L"NVIDIA RTX",false},{9,L"Microsoft Basic Render Driver",true}};
  r.gpu[10][1].engine3d=40.0;r.gpu[11][2].engine3d=30.0;r.gpu[12][2].engine3d=20.0;r.gpu[12][1].copy=5.0;r.gpu[13][9].engine3d=99.0;
  const auto loads=gpuLoads(r);assert(loads.size()==2&&loads.at(1)==40.0&&loads.at(2)==50.0&&busiestGpu(loads).first==2&&busiestGpu(loads).second==50.0); /* never 90 */
  assert(programGpu(r,12).first==2&&programGpu(r,12).second==20.0&&programGpu(r,13).second==0.0&&programGpu(r,99).second==0.0);
  r.gpu[14][2].engine3d=80.0;assert(gpuLoads(r).at(2)==100.0);
  assert(gpuName(r.adapters,1)==L"Intel UHD Graphics"&&gpuShortName(r.adapters,2)==L"NVIDIA"&&gpuName(r.adapters,77)==L"GPU");
  const std::vector<Adapter> twins={{1,L"NVIDIA RTX",false},{2,L"NVIDIA RTX",false}};assert(gpuName(twins,2)==L"NVIDIA RTX 2"&&gpuShortName(twins,1)==L"NVIDIA RTX 1");
  Reading vm;vm.adapters={{9,L"Microsoft Basic Render Driver",true}};vm.gpu[1][9].engine3d=7.0;assert(gpuLoads(vm).at(9)==7.0); /* no real GPU: the software one counts */
  Reading none;none.gpu[1][5].engine3d=7.0;assert(gpuLoads(none).at(5)==7.0&&gpuLoads(Reading{}).empty()&&busiestGpu({}).second==0.0);}
 assert(gpu.engine3d==42.0&&gpu.video==50.0&&gpu.copy==0.0&&gpu.busiest()==50.0);
 // Trust on real files: a Windows program (catalog or embedded signature) and an unsigned scratch file.
 wchar_t system[MAX_PATH]{};GetSystemDirectoryW(system,MAX_PATH);const auto signedFile=extras::trust(std::wstring(system)+L"\\notepad.exe");
 assert(signedFile.state==verdicts::Signed::Signed&&signedFile.publisher.find(L"Microsoft")!=std::wstring::npos);
 const auto host=extras::trust(std::wstring(system)+L"\\svchost.exe");assert(host.state==verdicts::Signed::Signed);
 wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);const std::wstring scratch=std::wstring(temp)+L"fixmere_monitor-unsigned-test.exe";
 {HANDLE f=CreateFileW(scratch.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_TEMPORARY,nullptr);assert(f!=INVALID_HANDLE_VALUE);DWORD n=0;const char text[]="not a program";WriteFile(f,text,sizeof(text),&n,nullptr);CloseHandle(f);}
 const auto plain=extras::trust(scratch);
 const std::wstring root=std::wstring(temp)+L"fixmere_monitor-runtime-test-"+std::to_wstring(GetCurrentProcessId());
 assert(CreateDirectoryW(root.c_str(),nullptr));
 const auto own=root+L"\\FixmereHome.exe";assert(CopyFileW(scratch.c_str(),own.c_str(),TRUE));
 const auto digest=extras::runtimeDigest(own);
 assert(digest.size()==64&&extras::matchesRuntimeFile(root,own,L"FixmereHome.exe",digest));
 assert(!extras::matchesRuntimeFile(root,own,L"FixmereHome.exe",std::wstring(64,L'0')));
 assert(!extras::matchesRuntimeFile(root,scratch,L"FixmereHome.exe",digest));
 DeleteFileW(own.c_str());RemoveDirectoryW(root.c_str());DeleteFileW(scratch.c_str());assert(plain.state==verdicts::Signed::Unsigned&&plain.publisher.empty());
 assert(extras::trust(L"").state==verdicts::Signed::Unknown&&extras::trust(std::wstring(temp)+L"fixmere_monitor-missing.exe").state==verdicts::Signed::Unknown);
 extras::Reader reader;reader.read();Sleep(300);const auto reading=reader.read();
 // The stand-in window Windows shows over a hung one must not count for the program that owns it.
 for(const wchar_t* kind:{L"Ghost",L"GhostTest"}){WNDCLASSW c{};c.lpfnWndProc=DefWindowProcW;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=kind;RegisterClassW(&c);HWND w=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,kind,L"",WS_POPUP,-32000,-32000,1,1,nullptr,nullptr,c.hInstance,nullptr);assert(w);
  ShowWindow(w,SW_SHOWNA);const auto seen=reader.read();assert(seen.windowsRead&&seen.windows.count(GetCurrentProcessId())==(std::wstring(kind)==L"Ghost"?0u:1u));DestroyWindow(w);}
 // Live leak and hang inputs: at least this test's own process must be counted and windows must be checked.
 assert(reading.windowsRead&&reading.counts.count(GetCurrentProcessId())&&reading.counts.at(GetCurrentProcessId()).handles>0.f);
 assert(extras::storeOrOwn(L"ChatGPT.exe",L"ChatGPT",L"Codex")==L"ChatGPT"&&extras::storeOrOwn(L"helper.exe",L"ChatGPT",L"Helper")==L"Helper"&&extras::storeOrOwn(L"codex.exe",L"ChatGPT",L"")==L"ChatGPT"&&extras::storeOrOwn(L"x.exe",L"",L"X")==L"X");
 {std::vector<DWORD> logo(100,0);for(int k=0;k<40;++k)logo[k]=0xFFFFFFFF;assert(extras::lostOnWhite(logo)&&extras::lostOnWhite(std::vector<DWORD>(100,0)));
  for(int k=0;k<10;++k)logo[k]=0xFF1060C0;assert(!extras::lostOnWhite(logo)); /* a white logo with a coloured part stays readable */
  std::vector<DWORD> tile(100,0xFFFFFFFF);assert(!extras::lostOnWhite(tile));}
 {wchar_t windows[MAX_PATH]{};GetWindowsDirectoryW(windows,MAX_PATH);const auto look=extras::appLook(std::wstring(windows)+L"\\explorer.exe",GetCurrentProcessId());assert(!look.name.empty()&&!look.store&&!look.icon);assert(extras::appLook(L"",0).name.empty()&&extras::appLook(L"C:\\no such\\WindowsApps\\x.exe",GetCurrentProcessId()).name.empty());}
 std::cout<<"PASS Fixmere Monitor extras: GPU instance parsing and engine sums, catalog/embedded trust with publisher, unsigned and missing files; live read gpu="<<reading.gpuRead<<" net="<<reading.netRead<<" processes with GPU="<<reading.gpu.size()<<" with sockets="<<reading.net.size()
  <<" counted="<<reading.counts.size()<<" windows="<<reading.windows.size()<<" pagesIn/s="<<reading.pressure.pagesIn<<" diskBusy%="<<reading.pressure.diskBusy<<" diskMs="<<reading.pressure.diskMs
  <<" crash log read="<<reading.crashesRead<<" programs with crashes="<<reading.crashes.size()<<"\n";
 // The Application log is readable without administrator rights; print what it holds so a live check can be compared with Event Viewer.
 assert(reading.crashesRead);
 // Windows 10 and 11 both give the program first and the module fourth: a crash without a module means the place is wrong.
 {int crashes=0,named=0;for(const auto& [program,c]:reading.crashes)if(c.crashes){++crashes;named+=!c.module.empty()&&c.module.find(L'.')!=std::wstring::npos;}assert(named*2>=crashes);}
 for(const auto& [program,c]:reading.crashes)std::wcout<<L"  "<<program<<L": "<<c.crashes<<L" crashes"<<(c.module.empty()?L"":L" in "+c.module)<<L", "<<c.hangs<<L" closed while hung\n";
}
