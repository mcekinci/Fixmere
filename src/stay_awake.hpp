#pragma once
#include <windows.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#pragma comment(lib,"user32.lib")
// Keeps the PC awake while Fixmere works. Closing the lid or choosing Sleep still works: that is the technician's choice.
namespace stay_awake{
// Modern Standby PCs (most new laptops) drop a program's request a few minutes after the sleep time when they run on battery,
// unless the screen stays on. Plugged in, the screen may turn off and lock as usual.
inline EXECUTION_STATE wanted(bool modernStandby,bool battery){return ES_CONTINUOUS|ES_SYSTEM_REQUIRED|(modernStandby&&battery?ES_DISPLAY_REQUIRED:0);}
inline bool modernStandby(){
 static const bool yes=[]{
  SYSTEM_POWER_CAPABILITIES power{};const HMODULE dll=LoadLibraryExW(L"powrprof.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(!dll)return false;
  const auto read=reinterpret_cast<BOOLEAN(WINAPI*)(PSYSTEM_POWER_CAPABILITIES)>(reinterpret_cast<void*>(GetProcAddress(dll,"GetPwrCapabilities")));
  const bool on=read&&read(&power)&&power.AoAc;FreeLibrary(dll);return on;}();
 return yes;
}
// One thread holds the request for the whole program, for as long as any work runs. It asks again every 30 seconds, so a
// charger that is unplugged halfway is noticed, whatever the thread that does the work is busy with.
struct Keeper{std::mutex lock;std::condition_variable wake;int users=0;bool runs=false;EXECUTION_STATE held=0;};
inline Keeper& keeper(){static Keeper* const k=new Keeper;return *k;} // never freed: the thread may still use it while the program ends
inline DWORD WINAPI watch(void*){
 auto& k=keeper();std::unique_lock<std::mutex> hold(k.lock);
 while(k.users){
  SYSTEM_POWER_STATUS now{};k.held=wanted(modernStandby(),GetSystemPowerStatus(&now)&&now.ACLineStatus==0);SetThreadExecutionState(k.held);
  k.wake.wait_for(hold,std::chrono::seconds(30));
 }
 SetThreadExecutionState(ES_CONTINUOUS);k.held=0;k.runs=false;return 0;
}
inline void change(int by){
 auto& k=keeper();std::lock_guard<std::mutex> hold(k.lock);k.users+=by;
 if(!k.users)k.wake.notify_one();
 else if(!k.runs)if(const HANDLE thread=CreateThread(nullptr,0,watch,nullptr,0,nullptr)){k.runs=true;CloseHandle(thread);}
}
// For a window whose work starts and ends in different messages; calling it twice with the same value does nothing.
inline void set(bool on){static bool held=false;if(on!=held){held=on;change(on?1:-1);}}
// The same with the arguments of SetThreadExecutionState, for code whose tests replace that call.
inline EXECUTION_STATE WINAPI request(EXECUTION_STATE state){set((state&ES_SYSTEM_REQUIRED)!=0);return state;}
// For a worker thread, until it ends.
struct Scope{Scope(){change(1);}~Scope(){change(-1);}Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;};
}
