#include "../src/knowledge_base.hpp"
#include <cassert>

int main(){
 assert(knowledge::valid());
 for(auto code:{0x18B,0x1A,0x3B,0x50,0x7E,0x9F,0xA,0xD1,0xEF,0x133,0x139,0x154,0x1E,0x124,0x116,0x119,0x13A,0x15F,0x191,0x1A8,0x1B8,0x1C8}){
  const auto* entry=knowledge::stopCode(code);
  assert(entry&&*entry->name&&*entry->plain&&entry->steps[0]&&*entry->steps[0]);
 }
 const auto* secure=knowledge::stopCode(0x18B);
 assert(std::wstring_view(secure->name)==L"SECURE_KERNEL_ERROR"&&secure->area==knowledge::Area::Windows);
 const std::wstring_view advice=secure->steps[0];
 assert(advice.find(L"csagent.sys")!=advice.npos&&advice.find(L"IT approval")!=advice.npos);
 assert(std::wstring_view(knowledge::stopCode(0x15F)->plain).find(L"live dump")!=std::wstring_view::npos);
 const auto* stop=knowledge::stopCode(0x154);
 assert(stop&&std::wstring_view(stop->name)==L"UNEXPECTED_STORE_EXCEPTION");
 assert(std::wstring_view(stop->plain)==L"The kernel memory store encountered an unexpected exception.");
 assert(knowledge::driver(L"STORNVME.SYS"));
 assert(knowledge::FixmereRepairError(5)&&!knowledge::FixmereRepairError(0));
 const auto* event=knowledge::event(L"Microsoft-Windows-DistributedCOM",10016,false,false);
 assert(event&&std::wstring_view(event->help.meaning)==L"A COM activation request lacked the specified permissions.");
 assert(!knowledge::event(L"Another provider",10016,false,false));
 assert(knowledge::event(L"Microsoft-Windows-GroupPolicy",1058,false,false));
 assert(knowledge::driver(L"storport.sys")->route==tool_links::Kind::Volume);
 assert(knowledge::driverFamily(L"Netwtw10.sys").name==knowledge::driverFamily(L"ndis.sys").name);
 for(auto file:{L"mtkwl6ex.sys",L"rt68cx21x64.sys",L"rt640x64.sys",L"bcmwl63a.sys"})assert(knowledge::driverFamily(file).name==knowledge::driverFamily(L"ndis.sys").name);
 assert(std::wstring_view(knowledge::driverFamily(L"other.sys").name)==L"driver"&&knowledge::driverFamily(L"ntoskrnl.exe").hidden);
 // Fixmere Repair does DISM before SFC and has Check Disk: no stop code sends the technician to the typed commands.
 for(const auto& code:knowledge::stops)for(const auto* step:code.steps)if(step){const std::wstring_view s=step;assert(s.find(L"scannow")==s.npos&&s.find(L"chkdsk")==s.npos);}
 assert(knowledge::ataSelfTest(8)&&!knowledge::ataSelfTest(9));
 assert(knowledge::nvmeSelfTest(15)&&!knowledge::nvmeSelfTest(10));
 assert(std::wstring_view(knowledge::healthField(knowledge::nvmeHealth,144).label)==L"Unsafe shutdowns");
}
