#include "fixture_data.hpp"
#include <cstdio>
#include <condition_variable>
#include <mutex>
#include <thread>
using namespace startup_ui;
static int failures=0;
#define CHECK(x) do{if(!(x)){std::printf("FAIL %d: %s\n",__LINE__,#x);++failures;}}while(false)
static void drain(Controller& c){for(unsigned n=0;c.busy()&&n<5000;++n){c.poll();std::this_thread::sleep_for(std::chrono::milliseconds(1));}CHECK(!c.busy());}
int main(){
 Controller inert;CHECK(!inert.refresh()&&!inert.busy()&&inert.error(View::Locations)==Error::NotConnected);
 auto data=syntheticInventory();data.entries[0].review=0x100000002ull;unsigned reads=0,applies=0,restores=0,confirms=0,copies=0;std::wstring copied;Hooks hooks;
 hooks.inventory=[&](const std::shared_ptr<Operation>&){++reads;return data;};hooks.clipboard=[&](const std::wstring& value){++copies;copied=value;return true;};hooks.confirm=[&](const std::wstring&){++confirms;return true;};hooks.confirmClose=[](const std::wstring&){return true;};
 hooks.apply=[&](const startup_core::ReviewPlan& plan,std::uint64_t review,const std::shared_ptr<Operation>& operation){++applies;CHECK(review==0x100000002ull&&operation->beginCommit());CHECK(plan.requiresDurableRecovery&&std::get<startup_core::RegistryState>(plan.expected.raw).bytes.size()==6);data.entries[0].snapshot.raw=plan.intended;return Result{Outcome::AppliedVerified,L"Fake verified mutation",data};};
 hooks.restore=[&](const Recovery& record,const std::shared_ptr<Operation>& operation){++restores;CHECK(record.id==0x200000001ull&&record.revision==9&&operation->beginCommit());data.recovery[0].state=RecoveryState::Applied;return Result{Outcome::AppliedVerified,L"Fake verified Undo",data};};
 Controller c(hooks);CHECK(c.refresh());drain(c);CHECK(reads==1&&c.totalCount()==2&&c.visibleCount()==2&&c.partialCount()==1);c.select(0);const auto selected=c.selectedKey();CHECK(!selected.empty());CHECK(c.details().find(L"hidden")!=std::wstring::npos);c.reveal(true);CHECK(c.details().find(L" tail")!=std::wstring::npos&&c.details().find(L"after")!=std::wstring::npos);CHECK(c.copy()&&copies==1&&copied.find(L"after")!=std::wstring::npos&&copied.find(wchar_t(0))==std::wstring::npos);
 c.chooseSource(2);CHECK(c.visibleCount()==1);c.chooseSource(0);c.setFilter(L"not found");CHECK(c.visibleCount()==0);c.setFilter(L"");CHECK(c.selectedKey()==selected);c.showEmpty(false);CHECK(c.sources().size()==3);c.showEmpty(true);CHECK(c.sources().size()==4);
 c.select(0);CHECK(c.action(startup_core::Action::Disable));drain(c);CHECK(applies==1&&confirms==1&&c.message().find(L"verified")!=std::wstring::npos);
 c.setView(View::Undo);CHECK(c.visibleCount()==1);c.select(0);c.reveal(true);CHECK(c.canUndo()&&c.details().find(L"REG_EXPAND_SZ")!=std::wstring::npos);CHECK(c.undo());drain(c);CHECK(restores==1&&!c.canUndo());
 c.setView(View::Locations);CHECK(c.refresh());drain(c);CHECK(c.selectedKey()==selected);CHECK(c.requestClose()&&c.readyToDestroy());

 // Grouped list, state pills, publisher, case-insensitive filter and Add on a fuller list.
 {auto preview=previewInventory();preview.entries[3].snapshot.state=State::Denied;Hooks h;h.inventory=[&](const std::shared_ptr<Operation>&){return preview;};h.apply=[](const startup_core::ReviewPlan&,std::uint64_t,const std::shared_ptr<Operation>&){return Result{};};
  unsigned adds=0;NewItem seen;
  h.add=[&](const NewItem& item,const std::shared_ptr<Operation>& op){++adds;seen=item;CHECK(op->beginCommit());return Result{Outcome::AppliedVerified,L"Added",preview};};
  Controller g(h);CHECK(!g.scanned());CHECK(g.refresh());drain(g);CHECK(g.scanned()&&g.totalCount()==14&&g.disabledCount()==2&&g.unreadableCount()==1);
  const auto groups=g.groups();CHECK(groups.size()==5&&groups[0].name==L"Apps for this user"&&groups[0].rows.size()==4&&groups[1].name==L"Apps for all users"&&groups[1].rows.size()==4&&groups[1].unreadable==1&&groups[1].unreadableState==L"Access denied"&&groups[2].name==L"Startup folders"&&groups[2].rows.size()==2&&groups[3].name==L"Services"&&groups[3].rows.size()==2&&groups[4].name==L"Scheduled tasks");
  const auto find=[&](const wchar_t* name){for(std::size_t r=0;r<g.visibleCount();++r)if(g.cell(r,0)==name)return r;CHECK(false);return std::size_t{0};};
  const auto denied=find(L"Discord");
  g.select(find(L"SecurityHealth"));const auto runKey=g.selectedKey();
  CHECK(g.windowsCount()==3&&g.hiddenWindowsCount()==3&&g.unreadableLocations()==L"Machine RunOnce / 64-bit");
  CHECK(g.cell(find(L"Unsigned Auto Service"),1).empty()&&g.cell(find(L"Unsigned Auto Service"),3)==L"Starts with Windows"&&g.tone(find(L"Unsigned Auto Service"))<0);
  CHECK(g.tone(find(L"Acme Update Service"))==1&&g.cell(find(L"Acme Update Check"),3)==L"Enabled");
   CHECK(g.cell(find(L"Acme Update Check"),2)==L"C:\\Program Files\\Acme\\check.exe --daily");
  g.setView(View::System);CHECK(g.totalCount()==0&&g.visibleCount()==0&&!g.canAdd());
  g.showWindowsItems(true);CHECK(g.totalCount()==3&&g.visibleCount()==3&&g.hiddenWindowsCount()==0);
  const auto trigger=find(L"Windows Trigger Service");
  CHECK(g.cell(trigger,3)==L"Started by Windows when needed"&&g.tone(trigger)<0);
  CHECK(g.cell(find(L"Windows Update Service"),3)==L"Starts shortly after sign-in"&&g.cell(find(L"Windows Logon Check"),3)==L"Off");
  g.select(trigger);const auto serviceKey=g.selectedKey();CHECK(!g.canApply()&&!g.action(startup_core::Action::Disable));
  g.select(find(L"Windows Logon Check"));CHECK(!g.canApply()&&!g.canEnable()&&!g.action(startup_core::Action::Enable));
  g.select(trigger);g.showWindowsItems(false);CHECK(!g.selectedRow()&&g.hiddenWindowsCount()==3);
  g.showWindowsItems(true);CHECK(g.selectedRow()&&g.selectedKey()==serviceKey);
  g.setView(View::Locations);CHECK(g.selectedRow()&&g.selectedKey()==runKey&&g.totalCount()==14);
  CHECK(g.cell(find(L"Driver Health Check"),3)==L"Disabled"&&g.cell(find(L"Driver Health Check"),2).find(L'\n')==std::wstring::npos);
  CHECK(g.cell(denied,3)==L"Access denied"&&g.tone(denied)<0&&groups[0].flagged==1);
  g.select(find(L"Spotify"));CHECK(!g.selectedIsDisabled());g.select(find(L"IntelGraphicsCommandCenter"));CHECK(g.selectedIsDisabled());
  g.setFilter(L"SPOTIFY");CHECK(g.visibleCount()==1&&g.groups().size()==1);g.setFilter(L"microsoft CORPORATION");CHECK(g.visibleCount()==2);g.setFilter(L"");CHECK(g.visibleCount()==14);
  CHECK(g.nameTaken(L"onedrive",false)&&!g.nameTaken(L"onedrive",true)&&g.nameTaken(L"securityhealth",true)&&!g.nameTaken(L"Brand new",false));
  CHECK(g.canAdd()&&g.addItem({L"Brand new",L"C:\\tool.exe",L"/quiet",false}));drain(g);CHECK(adds==1&&seen.name==L"Brand new"&&seen.arguments==L"/quiet"&&!seen.allUsers&&g.messageTone()==1&&g.message().find(L"Added")!=std::wstring::npos);
  g.setView(View::Undo);CHECK(!g.canAdd());CHECK(g.groups().size()==1&&g.groups()[0].name==L"Can be undone"&&g.cell(0,3)==L"Can be undone"&&g.tone(0)==1);}
 {
  auto fixture=previewInventory();auto service=std::find_if(fixture.entries.begin(),fixture.entries.end(),[](const Entry& entry){return entry.name==L"Acme Update Service";});
  CHECK(service!=fixture.entries.end());
  if(service!=fixture.entries.end()){
   service->restore=service->snapshot.raw;
   std::get<startup_core::ServiceState>(service->snapshot.raw).start=startup_core::Start::Disabled;
   CHECK(startupItem(*service)&&actionEligible(*service));
   service->restore.reset();CHECK(!startupItem(*service)&&!actionEligible(*service));
  }
 }
 // Delete is offered for an entry that is there, not for one that is off or delayed
 {auto list=syntheticInventory();list.entries[0].review=0x100000002ull;Hooks h;h.inventory=[&](const std::shared_ptr<Operation>&){return list;};h.confirm=[](const std::wstring&){return true;};h.apply=[&](const startup_core::ReviewPlan&,std::uint64_t,const std::shared_ptr<Operation>&){return Result{};};
  Controller g(h);const auto offered=[&]{CHECK(g.refresh());drain(g);g.select(0);return g.canDelete();};auto& raw=std::get<startup_core::RegistryState>(list.entries[0].snapshot.raw);CHECK(offered());raw.present=false;CHECK(!offered());raw.present=true;list.entries[0].insight.delay=3;CHECK(!offered());}
 // Flags, ticks, one change for several items, and its Undo
 {auto list=previewInventory();std::vector<std::vector<Wish>> asked;std::wstring question;std::vector<std::string> met;Outcome answer=Outcome::AppliedVerified;Hooks h;h.inventory=[&](const std::shared_ptr<Operation>&){return list;};h.confirm=[&](const std::wstring& text){question=text;return true;};
  h.settle=[&](const std::vector<Wish>& wishes,const std::shared_ptr<Operation>& op){asked.push_back(wishes);CHECK(op->beginCommit());Result r{answer,L"",list};r.done=met;return r;};
  Controller g(h);CHECK(g.refresh());drain(g);const auto find=[&](const wchar_t* name){for(std::size_t r=0;r<g.visibleCount();++r)if(g.cell(r,0)==name)return r;return std::size_t{999};};
  g.setView(View::Flagged);CHECK(g.flaggedCount()==4&&g.visibleCount()==4&&g.totalCount()==4&&find(L"OneDrive")==999&&find(L"Discord")==999); /* Discord is off already */
  const auto groups=g.groups();CHECK(groups.size()==2&&groups[0].name==L"Can probably go"&&groups[0].rows.size()==3&&groups[1].name==L"Worth a look"&&groups[1].rows.size()==1&&g.cell(groups[1].rows[0],0)==L"Backup tray.lnk");
  CHECK(g.tickedCount()==0&&!g.canSettle(Wish::To::Off)&&g.adviceCell(find(L"Steam"))==L"Safe to turn off: Games update when it is opened"&&g.effectCell(find(L"Steam"))==L"High, 2.4 s, 61 MB"&&g.effectCell(find(L"AdobeAAMUpdater"))==L"Not measured");
  g.tick(find(L"Steam"),true);g.tick(find(L"Spotify"),true);CHECK(g.tickedCount()==2&&g.canSettle(Wish::To::Off)&&!g.canSettle(Wish::To::On));
  g.setFilter(L"steam");CHECK(g.tickedCount()==1&&g.chosen().size()==1);g.setFilter(L""); /* a tick behind the filter changes nothing */
  CHECK(g.settle(Wish::To::Off));drain(g);CHECK(asked.size()==1&&asked[0].size()==2&&asked[0][0].to==Wish::To::Off&&question.find(L"2 startup items")!=question.npos&&question.find(L"Spotify")!=question.npos&&g.tickedCount()==0&&g.canRevert());
  CHECK(g.revert());drain(g);CHECK(asked.size()==2&&asked[1].size()==2&&asked[1][0].to==Wish::To::On&&!g.canRevert());
  /* a delay: a folder shortcut and a kept item cannot have one, the rest can */
  g.setView(View::Locations);g.select(find(L"SecurityHealth"));CHECK(!g.settle(Wish::To::Delayed,3)&&asked.size()==2&&g.message().find(L"should start with Windows")!=std::wstring::npos&&g.messageTone()==2);
  g.tick(find(L"Dropbox.lnk"),true);g.tick(find(L"OneDrive"),true);CHECK(g.settle(Wish::To::Delayed,3));drain(g);CHECK(asked.size()==3&&asked[2].size()==2&&asked[2][0].minutes==3&&(asked[2][0].refused.empty()!=asked[2][1].refused.empty()));
  /* partly done: said as a warning, and still undoable */
  answer=Outcome::Some;g.select(find(L"Steam"));met={g.selectedKey()};g.tick(find(L"Steam"),true);g.tick(find(L"Spotify"),true);CHECK(g.settle(Wish::To::Off));drain(g);CHECK(g.messageTone()==2&&g.canRevert());answer=Outcome::Failed;g.select(find(L"Spotify"));CHECK(g.settle(Wish::To::Off));drain(g);CHECK(g.messageTone()==3&&g.revert());drain(g);CHECK(asked.back().size()==1&&asked.back()[0].name==L"Steam");
  g.select(find(L"Discord"));CHECK(!g.tickable(find(L"Discord"))&&!g.canSettle(Wish::To::Off)&&g.canSettle(Wish::To::On));
  for(auto& e:list.entries)if(e.name==L"Discord")e.insight.delay=5;CHECK(g.refresh());drain(g);CHECK(g.cell(find(L"Discord"),3)==L"After 5 min"&&!g.canDelete()&&!g.selectedIsDisabled()&&g.tickable(find(L"Discord"))&&g.canSettle(Wish::To::On)&&g.disabledCount()==2);
  for(auto& e:list.entries)if(e.name==L"Discord"){std::get<startup_core::RegistryState>(e.snapshot.raw).present=true;e.insight.returned=true;e.insight.advice={startup_insight::Kind::Look,L"back"};}CHECK(g.refresh());drain(g);CHECK(g.cell(find(L"Discord"),3)==L"Starts twice"&&g.flaggedCount()==5);
  for(auto& e:list.entries)if(e.name==L"Discord")e.insight.changed=true;CHECK(g.refresh());drain(g);CHECK(g.cell(find(L"Discord"),3)==L"Came back changed");
  /* Undo sees that the item was changed by something else, and leaves it alone */
  answer=Outcome::AppliedVerified;g.select(find(L"Steam"));CHECK(g.settle(Wish::To::Off));drain(g);CHECK(g.canRevert());const auto before=asked.size();
  for(auto& e:list.entries)if(e.name==L"Steam")std::get<startup_core::RegistryState>(e.snapshot.raw).bytes.push_back(1);CHECK(g.refresh());drain(g);
  CHECK(!g.revert()&&asked.size()==before&&!g.canRevert()&&g.messageTone()==2&&g.message().find(L"changed since then")!=std::wstring::npos);
  /* a service has one delay, and can go back to a normal start */
  {const auto row=[&]{g.select(find(L"Acme Update Service"));return g.delayChoices();};auto choices=row();CHECK(choices.size()==2&&choices[0].label==L"Start shortly after Windows"&&!choices[0].now&&!choices[1].ready);
   CHECK(g.settle(Wish::To::Delayed,1));drain(g);CHECK(question.find(L"minute")==question.npos&&question.find(L"shortly after Windows")!=question.npos);
   for(auto& e:list.entries)if(e.name==L"Acme Update Service")std::get<startup_core::ServiceState>(e.snapshot.raw).delayed=true;CHECK(g.refresh());drain(g);choices=row();CHECK(choices[0].now&&choices[1].ready&&choices[1].minutes==0);
   CHECK(g.settle(Wish::To::On));drain(g);CHECK(asked.back()[0].to==Wish::To::On&&g.canRevert()&&g.revert());drain(g);CHECK(asked.back()[0].to==Wish::To::Delayed);
   row();CHECK(g.settle(Wish::To::Off));drain(g);CHECK(g.revert());drain(g);CHECK(asked.back()[0].to==Wish::To::On); /* turned off: its saved start comes back */
   g.select(find(L"OneDrive"));CHECK(g.delayChoices().size()==4&&!g.delayChoices()[3].ready);}
  {auto twice=previewInventory();auto other=twice.entries[3];auto& id=std::get<startup_core::RegistryId>(other.snapshot.id);id.hive=startup_core::Hive::Machine;other.source=6;other.name=L"discord.lnk";twice.entries.push_back(other);
   Hooks two;two.inventory=[&](const std::shared_ptr<Operation>&){return twice;};Controller d(two);d.refresh();while(d.busy()){d.poll();Sleep(1);}
   CHECK(d.place(twice.entries[3]).find(L"Current user Run")==0&&d.fullName(other).find(L"discord.lnk (Machine Run")==0&&d.place(twice.entries[0]).empty());}
  g.setView(View::Times);CHECK(g.visibleCount()==0&&!g.canAdd()&&!g.canSettle(Wish::To::Off)&&!g.canRevert()&&g.help().state==startup_insight::Help::State::Faster);
 }
 // Several items: stopping leaves the rest as they are. One item: the change cannot be stopped.
 for(const bool many:{true,false}){auto list=previewInventory();std::promise<void> in,out;auto gate=out.get_future().share();auto started=in.get_future();bool stop=false;Hooks h;h.inventory=[&](const std::shared_ptr<Operation>&){return list;};h.confirm=[](const std::wstring&){return true;};
  h.settle=[&](const std::vector<Wish>&,const std::shared_ptr<Operation>& op){CHECK(op->beginCommit());op->several=many;in.set_value();gate.wait();stop=op->stopNext;return Result{Outcome::Some,L"",list};};
  Controller g(h);CHECK(g.refresh());drain(g);g.select(0);CHECK(g.settle(Wish::To::Off));started.wait();g.cancel();CHECK((g.message().find(L"Stopping after this item")==0)==many);out.set_value();drain(g);CHECK(stop==many);}
 // Undo history: newest first
 {auto list=previewInventory();auto older=list.recovery[0];older.id=7;older.name=L"Another";older.created-=5;list.recovery[0].name=L"Newest";list.recovery.insert(list.recovery.begin(),older);Hooks h;h.inventory=[&](const std::shared_ptr<Operation>&){return list;};Controller g(h);g.setView(View::Undo);CHECK(g.refresh());drain(g);CHECK(g.cell(0,0)==L"Newest"&&g.cell(1,0)==L"Another");}
 std::printf("%s (%d failures)\n",failures?"FAIL":"PASS",failures);return failures?1:0;
}
