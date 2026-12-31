#define ROOT_ENTRY
#define HOME_ENTRY
#define NATIVE_HOME_ENTRY
#define LAUNCH_PAYLOAD_TEST
#include "../src/launch_payload.cpp"
#include <cassert>
#include <iostream>
int main(){
#ifdef _WIN64
 assert(!wcscmp(Route(0,true),L"..\\..\\Legacy\\X64\\FixmereHome.exe"));
#else
 assert(!wcscmp(Route(0,true),L"..\\..\\Legacy\\X86\\FixmereHome.exe"));
#endif
 std::cout<<"PASS: Fixmere Files Home bridge selects the native dashboard; no process launched\n";
}
