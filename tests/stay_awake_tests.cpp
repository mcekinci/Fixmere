#include "../src/stay_awake.hpp"
#include <cstdio>
static EXECUTION_STATE held(){Sleep(200);auto& k=stay_awake::keeper();std::lock_guard<std::mutex> hold(k.lock);return k.held;}
int main(int argc,char**){
 using namespace stay_awake;int failed=0;const auto check=[&](bool ok,const char* what){printf("%s %s\n",ok?"PASS":"FAIL",what);failed+=!ok;};
 check(wanted(false,true)==(ES_CONTINUOUS|ES_SYSTEM_REQUIRED)&&wanted(true,false)==(ES_CONTINUOUS|ES_SYSTEM_REQUIRED),"plugged in, or an older PC: the screen may turn off");
 check((wanted(true,true)&ES_DISPLAY_REQUIRED)!=0,"Modern Standby on battery: the screen stays on, or the PC would sleep");
 set(true);set(true);check((held()&ES_SYSTEM_REQUIRED)!=0,"work holds the PC awake");
 if(argc>1)Sleep(8000); // time to look at "powercfg /requests"
 {Scope scope;set(false);check((held()&ES_SYSTEM_REQUIRED)!=0,"one job ends while another runs: still awake");}
 check(!held(),"the end of the last work lets it sleep again");
 set(true);set(false);set(true);check(held()!=0,"stopped and started at once: awake");set(false);check(!held(),"and free again");
 printf("this PC: %s\n",modernStandby()?"Modern Standby":"classic sleep");return failed;
}
