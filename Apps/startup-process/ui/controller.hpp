#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma comment(lib,"user32.lib")
#include "../startup_core.hpp"
#include "../insight/startup_insight.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <set>
namespace startup_ui {
using startup_core::State;
enum class View { Locations, Flagged, Undo, System, Times }; // Times has no rows: it shows timing(). Flagged and System show the same entries as Locations, split by flaggedItem() and systemItem(). The value is the bit in Source::views.
constexpr std::size_t slot(View v){return static_cast<std::size_t>(v);}
constexpr bool startupView(View v){return v!=View::Undo;}
constexpr bool itemsView(View v){return v==View::Locations||v==View::Flagged;}
struct Source {std::uint64_t id=0;std::wstring name,detail;State state=State::Pending;unsigned views=1;std::uint32_t error=0;std::uint8_t group=0xff;};
struct Entry {std::uint64_t source=0;startup_core::Snapshot snapshot;startup_core::Safety safety;std::wstring name,command,image,company,architecture,signer,issuer,hash,sizeDates,detail;std::optional<startup_core::RawState> restore;std::uint64_t review=0;std::wstring inspection,inspectionValues;std::vector<std::wstring> publisherImages;bool microsoftSigned=false;startup_insight::Insight insight;};
enum class RecoveryState { Available, Applied, Incomplete, Conflicting, NotApplied, Restored };
struct Recovery {std::uint64_t id=0,revision=0,source=0;std::wstring name,before,after,when,detail;RecoveryState state=RecoveryState::Incomplete;std::array<std::uint8_t,16> token{};std::uint64_t review=0;bool restoreReady=true;std::wstring inspection,inspectionValues;std::size_t targetKind=0;bool resolveCopy=false;std::uint64_t created=0;bool turnsOff=false;};
using Selection=std::variant<Entry,Recovery>;
struct Inventory {std::vector<Source> sources;std::vector<Entry> entries;std::vector<Recovery> recovery;startup_insight::Timing timing;};
// The state one item should end in. Several can be asked for at once; refused: why this one is left alone.
struct Wish {enum class To {Off,On,Delayed} to=To::Off;std::string key;std::wstring name;unsigned minutes=0;std::wstring refused;std::optional<startup_core::RawState> after;unsigned afterDelay=0;}; // after, afterDelay: how a change left the item, so its Undo sees that something else changed it since
enum class Outcome { NoChange, CancelledBeforeWrite, AppliedVerified, Partial, ChangedUnverified, Conflict, Denied, Failed, Some };
inline const wchar_t* outcomeText(Outcome value){switch(value){case Outcome::NoChange:return L"Nothing changed.";case Outcome::CancelledBeforeWrite:return L"Cancelled. Nothing changed.";case Outcome::AppliedVerified:return L"Done. The change was applied and verified.";case Outcome::Partial:return L"Only part of the change was made. Refresh to see what changed.";case Outcome::ChangedUnverified:return L"The item may have changed, but this could not be verified. Refresh and check Undo history.";case Outcome::Conflict:return L"This item changed since it was read. Refresh and try again.";case Outcome::Denied:return L"Access denied.";case Outcome::Some:return L"Not everything was changed.";default:return L"The change failed. Refresh to see the current state.";}}
enum class Phase { Running, CancelRequested, Committing };
struct Operation {std::atomic<Phase> phase{Phase::Running};std::atomic<bool> stopWaiting{false},several{false},stopNext{false}; /* several: the change can still stop between two items */ std::atomic<ULONGLONG> deadline{0};bool cancelled()const{const auto end=deadline.load();return phase.load()==Phase::CancelRequested||(end&&GetTickCount64()>=end);}
 bool beginCommit(){auto expected=Phase::Running;return phase.compare_exchange_strong(expected,Phase::Committing);}
 bool cancel(){auto expected=Phase::Running;return phase.compare_exchange_strong(expected,Phase::CancelRequested)||expected==Phase::CancelRequested;}};
struct Result {Outcome outcome=Outcome::Failed;std::wstring detail;std::optional<Inventory> refreshed;std::vector<std::string> done;}; // done: the wishes that were met, by key
struct NewItem {std::wstring name,program,arguments;bool allUsers=false;};
struct Hooks {
 std::function<Inventory(const std::shared_ptr<Operation>&)> inventory;
 std::function<Inventory(const Selection&,const std::shared_ptr<Operation>&)> inspect;
 std::function<Result(const startup_core::ReviewPlan&,std::uint64_t,const std::shared_ptr<Operation>&)> apply;
 std::function<Result(const Recovery&,const std::shared_ptr<Operation>&)> restore,reconcile;
 std::function<Result(const NewItem&,const std::shared_ptr<Operation>&)> add;
 std::function<Result(const std::vector<Wish>&,const std::shared_ptr<Operation>&)> settle;
 std::function<bool(const std::wstring&)> confirm,confirmClose,clipboard,openLocation;
};
struct SourceChoice {std::uint64_t id=0;std::wstring name;State state=State::Pending;std::size_t count=0;};
enum class Error { None, NotConnected, Worker, Allocation, InvalidInventory, Refused, Cancelled };
inline const wchar_t* stateText(State s){switch(s){case State::Known:return L"OK";case State::Empty:return L"Nothing found";case State::Pending:return L"Not checked yet";case State::Partial:return L"Partial";case State::Denied:return L"Access denied";case State::Unsupported:return L"Unsupported";case State::Stale:return L"Stale";default:return L"Failed";}}
inline const wchar_t* recoveryText(RecoveryState s){switch(s){case RecoveryState::Available:return L"Can be undone";case RecoveryState::Applied:return L"Changed again later";case RecoveryState::NotApplied:return L"Not applied";case RecoveryState::Restored:return L"Undone";case RecoveryState::Conflicting:return L"Changed since";default:return L"Needs a check";}}
inline std::wstring safeText(const std::wstring& text){
 bool escaped=false;for(std::size_t n=0;n<text.size();++n){const auto c=static_cast<std::uint16_t>(text[n]);if(c>=0xd800&&c<=0xdbff&&n+1<text.size()&&text[n+1]>=0xdc00&&text[n+1]<=0xdfff){++n;continue;}if((c<32&&c!=9&&c!=10&&c!=13)||(c>=0x7f&&c<=0x9f)||(c>=0xd800&&c<=0xdfff))escaped=true;}
 std::wstring out;const wchar_t* hex=L"0123456789ABCDEF";
 for(std::size_t n=0;n<text.size();++n){const auto c=static_cast<std::uint16_t>(text[n]);
  if(c>=0xd800&&c<=0xdbff&&n+1<text.size()&&text[n+1]>=0xdc00&&text[n+1]<=0xdfff){out+=text[n];out+=text[++n];continue;}
  if((c<32&&c!=9&&c!=10&&c!=13)||(c>=0x7f&&c<=0x9f)||(c>=0xd800&&c<=0xdfff)){out+=L"\\u";for(int shift=12;shift>=0;shift-=4)out+=hex[(c>>shift)&15];}else{if(escaped&&c==L'\\')out+=L'\\';out+=text[n];}
 }return out;
}
inline std::wstring fold(std::wstring text){if(!text.empty())CharLowerBuffW(text.data(),static_cast<DWORD>(text.size()));return text;} // filter matching ignores case
inline std::wstring wide(const std::u16string& s){return {s.begin(),s.end()};}
inline bool systemItem(const Entry& e){
 return e.microsoftSigned&&(std::holds_alternative<startup_core::ServiceId>(e.snapshot.id)||std::holds_alternative<startup_core::TaskId>(e.snapshot.id));
}
inline bool startupItem(const Entry& e){
 if(systemItem(e))return false;
 const auto service=std::get_if<startup_core::ServiceState>(&e.snapshot.raw);
 return !service||service->start==startup_core::Start::Automatic||e.restore.has_value();
}
// Off as Windows sees it. An item on a delay is off here too: its own entry is gone and a task starts it.
inline bool entryOff(const Entry& e){if(e.snapshot.state!=State::Known)return false;if(const auto r=std::get_if<startup_core::RegistryState>(&e.snapshot.raw))return !r->present;if(const auto f=std::get_if<startup_core::FolderState>(&e.snapshot.raw))return !f->active;if(const auto t=std::get_if<startup_core::TaskState>(&e.snapshot.raw))return t->present&&!t->enabled;if(const auto v=std::get_if<startup_core::ServiceState>(&e.snapshot.raw))return v->start==startup_core::Start::Disabled;return false;}
inline bool delayedService(const Entry& e){const auto s=std::get_if<startup_core::ServiceState>(&e.snapshot.raw);return s&&s->start==startup_core::Start::Automatic&&s->delayed;}
inline bool startsAtSignIn(const Entry& e){return !entryOff(e)||e.insight.delay;}
inline bool flaggedItem(const Entry& e){return startupItem(e)&&startsAtSignIn(e)&&startup_insight::flagged(e.insight.advice.kind)&&(!e.insight.delay||e.insight.returned);}
inline bool actionEligible(const Entry& e){
 if(systemItem(e)||e.snapshot.state!=State::Known||e.safety.assessment!=State::Known||e.safety.self||e.safety.critical||e.safety.protectedTarget)return false;
 const auto service=std::get_if<startup_core::ServiceState>(&e.snapshot.raw);
 if(service)return e.safety.ordinaryService&&e.safety.verifiedNonMicrosoft&&
  (service->start==startup_core::Start::Automatic||service->start==startup_core::Start::Manual||
   (service->start==startup_core::Start::Disabled&&e.restore.has_value()));
 const auto task=std::get_if<startup_core::TaskState>(&e.snapshot.raw);
 return !task||task->present;
}
// Why this item cannot get a delayed start; empty when it can.
inline std::wstring delayRefusal(const Entry& e){
 if(e.insight.advice.kind==startup_insight::Kind::Keep)return L"This item should start with Windows, so it is not delayed.";
 if(e.insight.returned)return L"This program put its own start entry back, so a delay does not hold. Its settings may have a start option.";
 if(std::holds_alternative<startup_core::ServiceId>(e.snapshot.id))return {};
 if(std::holds_alternative<startup_core::TaskId>(e.snapshot.id))return L"This is a scheduled task: its own trigger decides when it starts.";
 if(std::holds_alternative<startup_core::FolderId>(e.snapshot.id))return L"Items in a Startup folder cannot be delayed here. Use Add item instead, then delay that one.";
 const auto& key=std::get<startup_core::RegistryId>(e.snapshot.id).key;return key.size()>=4&&key.compare(key.size()-4,4,u"\\Run")==0?std::wstring{}:L"This item runs only once, so there is nothing to delay.";
}
// The change that brings an entry to the asked state.
inline std::optional<startup_core::RawState> intended(const Entry& e,startup_core::Action action,startup_core::Start start=startup_core::Start::Manual,bool delayed=false){
 auto value=e.snapshot.raw;const bool on=action==startup_core::Action::Enable;
 if(auto registry=std::get_if<startup_core::RegistryState>(&value))registry->present=on;
 else if(auto folder=std::get_if<startup_core::FolderState>(&value))folder->active=on;
 else if(auto task=std::get_if<startup_core::TaskState>(&value)){if(action==startup_core::Action::DeleteEntry)task->present=false;else task->enabled=on;}
 else if(auto service=std::get_if<startup_core::ServiceState>(&value)){if(on){if(!e.restore)return {};return e.restore;}service->start=action==startup_core::Action::Disable?startup_core::Start::Disabled:start;service->delayed=action==startup_core::Action::ServiceStart&&delayed;}
 return value;
}
inline void keyNumber(std::string& key,std::uint64_t n){for(unsigned k=0;k<8;++k){key.push_back(static_cast<char>(n&255));n>>=8;}}
inline void keyText(std::string& key,const std::u16string& text){keyNumber(key,text.size());for(auto c:text){key.push_back(static_cast<char>(c&255));key.push_back(static_cast<char>(c>>8));}}
inline std::string identityKey(const startup_core::Identity& identity){std::string key(1,static_cast<char>(identity.index()));
 std::visit([&](const auto& id){using T=std::decay_t<decltype(id)>;keyText(key,id.machine);
  if constexpr(std::is_same_v<T,startup_core::RegistryId>){keyNumber(key,static_cast<unsigned>(id.hive));keyNumber(key,static_cast<unsigned>(id.view));keyText(key,id.key);keyText(key,id.name);}
  else if constexpr(std::is_same_v<T,startup_core::FolderId>){keyNumber(key,id.common);keyText(key,id.path);keyNumber(key,id.volume);keyNumber(key,id.fileLow);keyNumber(key,id.fileHigh);}
  else if constexpr(std::is_same_v<T,startup_core::TaskId>)keyText(key,id.path);else keyText(key,id.key);
 },identity);return key;}
inline std::wstring identityText(const startup_core::Identity& identity){return std::visit([](const auto& id){using T=std::decay_t<decltype(id)>;std::wstring out=L"Target: "+wide(id.machine)+L"\r\n";
 if constexpr(std::is_same_v<T,startup_core::RegistryId>)out+=(id.hive==startup_core::Hive::User?L"HKCU / ":L"HKLM / ")+std::wstring(id.view==startup_core::View::Native32?L"32-bit":L"64-bit")+L"\r\nKey: "+wide(id.key)+L"\r\nValue: "+wide(id.name);
 else if constexpr(std::is_same_v<T,startup_core::FolderId>)out+=L"Entry: "+wide(id.path)+L"\r\nVolume/file identity: "+std::to_wstring(id.volume)+L" / "+std::to_wstring(id.fileHigh)+L":"+std::to_wstring(id.fileLow);
 else if constexpr(std::is_same_v<T,startup_core::TaskId>)out+=L"Task: "+wide(id.path);else out+=L"Service: "+wide(id.key);return out;
 },identity);}
// limit: at most this many bytes are written out; the rest is counted, not formatted (the bytes themselves stay in the record).
inline std::wstring hexBytes(const startup_core::Bytes& bytes,std::size_t limit=SIZE_MAX){const wchar_t* hex=L"0123456789ABCDEF";std::wstring out;const auto shown=(std::min)(bytes.size(),limit);out.reserve(shown*3);for(std::size_t i=0;i<shown;++i){const auto c=bytes[i];if(!out.empty())out+=L' ';out+=hex[c>>4];out+=hex[c&15];}if(shown<bytes.size())out+=L" ... ("+std::to_wstring(bytes.size()-shown)+L" more bytes)";return out;}
inline std::wstring rawText(const startup_core::RawState& raw,std::size_t limit=SIZE_MAX){return std::visit([limit](const auto& value){using T=std::decay_t<decltype(value)>;
 if constexpr(std::is_same_v<T,startup_core::RegistryState>)return L"Present: "+std::to_wstring(value.present)+L" / raw type "+std::to_wstring(value.type)+L"\r\nRaw bytes: "+hexBytes(value.bytes,limit);
 else if constexpr(std::is_same_v<T,startup_core::FolderState>)return L"Active entry: "+std::to_wstring(value.active)+L"\r\nEntry bytes: "+hexBytes(value.content,limit)+L"\r\nRestore metadata: "+hexBytes(value.restoreMetadata,limit)+L"\r\nRestore scope proved: "+std::to_wstring(value.restoreScopeProved);
 else if constexpr(std::is_same_v<T,startup_core::TaskState>){std::wstring text=L"Present/enabled: "+std::to_wstring(value.present)+L" / "+std::to_wstring(value.enabled)+L"\r\nPrincipal: "+wide(value.principal)+L"\r\nDefinition: "+wide(value.xml)+L"\r\nTriggers:";for(const auto& trigger:value.triggers)text+=L"\r\n"+wide(trigger);return text;}
 else return L"Start type: "+std::to_wstring(static_cast<unsigned>(value.start))+L" / delayed: "+std::to_wstring(value.delayed)+L"\r\nImage: "+wide(value.image)+L"\r\nAccount: "+wide(value.account)+L"\r\nConfiguration: "+hexBytes(value.configuration);
 },raw);}
struct InvalidInventory {};
inline std::wstring plainName(const std::wstring& name){auto out=fold(name);if(out.size()>4&&out.compare(out.size()-4,4,fold(L".lnk"))==0)out.resize(out.size()-4);return out;}
struct Prepared {Inventory data;std::array<std::vector<std::string>,5> keys;std::array<std::vector<std::wstring>,5> search;std::array<std::map<std::string,std::size_t>,5> index;std::map<std::uint64_t,std::size_t> sourceIndex;std::array<std::size_t,5> total{};std::map<std::wstring,unsigned> names;}; // names: how often each startup item name occurs. // The startup tabs index every entry so selection keys remain stable.
inline std::shared_ptr<const Prepared> prepare(Inventory data){
 if(data.sources.size()>512||data.entries.size()>100000||data.recovery.size()>100000)throw InvalidInventory{};
 auto out=std::make_shared<Prepared>();out->data=std::move(data);
 for(std::size_t i=0;i<out->data.sources.size();++i){const auto& s=out->data.sources[i];if(!s.id||s.views>7||!out->sourceIndex.emplace(s.id,i).second)throw InvalidInventory{};}
 const auto add=[&](View view,std::uint64_t source,std::string key,std::wstring search){const auto v=slot(view);const auto found=out->sourceIndex.find(source);if(found==out->sourceIndex.end()||!(out->data.sources[found->second].views&(1u<<(startupView(view)?0:v)))||!out->index[v].emplace(key,out->keys[v].size()).second)throw InvalidInventory{};out->keys[v].push_back(std::move(key));out->search[v].push_back(fold(std::move(search)));};
 for(const auto& row:out->data.entries){if(row.snapshot.id.index()!=row.snapshot.raw.index())throw InvalidInventory{};const auto key=identityKey(row.snapshot.id);const auto search=row.name+L"\n"+row.command+L"\n"+row.image+L"\n"+row.company+L"\n"+row.signer;add(View::Locations,row.source,key,search);add(View::Flagged,row.source,key,search);add(View::System,row.source,key,search);if(flaggedItem(row))++out->total[slot(View::Flagged)];if(systemItem(row))++out->total[slot(View::System)];else if(startupItem(row))++out->total[slot(View::Locations)];if(!systemItem(row))++out->names[plainName(row.name)];}
 for(const auto& row:out->data.recovery){if(!row.id)throw InvalidInventory{};std::string key;if(row.token==std::array<std::uint8_t,16>{}){key+='i';keyNumber(key,row.id);}else{key+='t';for(auto byte:row.token)key.push_back(static_cast<char>(byte));}keyNumber(key,row.source);add(View::Undo,row.source,std::move(key),row.name+L"\n"+row.when+L"\n"+recoveryText(row.state));}
 out->total[slot(View::Undo)]=out->keys[slot(View::Undo)].size();
 return out;
}
inline Inventory supportedLocations(){Inventory data;std::uint64_t id=1;
 for(const auto hive:{L"Current user",L"Machine"})for(const auto run:{L"Run",L"RunOnce"})for(const auto view:{L"32-bit",L"64-bit"}){data.sources.push_back({id++,std::wstring(hive)+L" "+run+L" / "+view,L"Not scanned",State::Pending,5,0});data.sources.back().group=hive[0]==L'C'?0:1;}
 const std::uint8_t folderGroups[]={2,2,4,3}; // user folder, common folder, scheduled tasks, services
 for(const auto name:{L"Current-user Startup folder",L"Common Startup folder",L"Logon scheduled tasks",L"Ordinary services"}){data.sources.push_back({id++,name,L"Not scanned",State::Pending,5,0});data.sources.back().group=folderGroups[data.sources.size()-9];}
 return data;
}
class Controller {
 enum class Kind { Read, Apply, Undo, Reconcile };
 struct Completion {std::shared_ptr<const Prepared> data;Result result;Error error=Error::None;};
 Hooks hooks_;View view_=View::Locations,jobView_=View::Locations,queuedView_=View::Locations;Kind kind_=Kind::Read;
 std::shared_ptr<const Prepared> data_;std::vector<SourceChoice> sources_;std::vector<std::size_t> rows_;std::optional<std::size_t> selectedVisible_;
 std::array<std::string,5> selected_;std::array<std::wstring,5> notes_;std::array<Error,5> errors_{};std::array<int,5> tones_{};
 std::array<std::uint64_t,5> source_{};std::array<std::wstring,5> filters_;std::array<bool,5> reveal_{};std::array<std::optional<Outcome>,5> outcomes_;bool showEmpty_=true,showWindows_=false,queued_=false,closing_=false,requiresRefresh_=false,inspection_=false;
 std::set<std::string> ticked_;std::vector<Wish> undo_,pendingUndo_;
 std::uint64_t generation_=0,activeGeneration_=0;std::future<Completion> work_;std::shared_ptr<Operation> operation_;
 void fail(View v,Error e)noexcept{errors_[slot(v)]=e;notes_[slot(v)].clear();tones_[slot(v)]=e==Error::NotConnected?2:3;}
 void note(View v,const std::wstring& s){notes_[slot(v)]=s;errors_[slot(v)]=Error::None;tones_[slot(v)]=0;}
 std::uint64_t rowSource(View v,std::size_t n,const Prepared& p)const{return startupView(v)?p.data.entries[n].source:p.data.recovery[n].source;}
 const std::wstring& name(View v,std::size_t n,const Prepared& p)const{return startupView(v)?p.data.entries[n].name:p.data.recovery[n].name;}
 void rebuild(std::shared_ptr<const Prepared> next){
  std::vector<std::size_t> rows;std::vector<SourceChoice> sources{{0,L"All supported sources",State::Known,0}};const auto v=slot(view_);std::map<std::uint64_t,std::size_t> counts;const auto needle=fold(filters_[v]);
  for(std::size_t i=0;i<next->keys[v].size();++i){if(startupView(view_)){
   const auto& entry=next->data.entries[i];
   if(view_==View::System?(!showWindows_||!systemItem(entry)):view_==View::Flagged?!flaggedItem(entry):!startupItem(entry))continue;
  }++counts[rowSource(view_,i,*next)];if((!source_[v]||source_[v]==rowSource(view_,i,*next))&&(needle.empty()||next->search[v][i].find(needle)!=std::wstring::npos))rows.push_back(i);}
  sources[0].count=view_==View::System&&!showWindows_?0:next->total[v];for(const auto& s:next->data.sources)if(s.views&(1u<<(itemsView(view_)?0:v))){const auto count=counts[s.id];if(showEmpty_||count||s.id==source_[v]||!(s.state==State::Known||s.state==State::Empty))sources.push_back({s.id,s.name,s.state,count});}
  std::stable_sort(rows.begin(),rows.end(),[&](std::size_t a,std::size_t b){const auto& x=name(view_,a,*next);const auto& y=name(view_,b,*next);if(!startupView(view_)&&next->data.recovery[a].created!=next->data.recovery[b].created)return next->data.recovery[a].created>next->data.recovery[b].created;return x==y?next->keys[v][a]<next->keys[v][b]:x<y;});
  std::optional<std::size_t> selected;for(std::size_t i=0;i<rows.size();++i)if(next->keys[v][rows[i]]==selected_[v]){selected=i;break;}
  for(auto it=ticked_.begin();it!=ticked_.end();){const auto found=next->index[0].find(*it);it=found==next->index[0].end()||!tickable(next->data.entries[found->second])?ticked_.erase(it):std::next(it);}
  data_=std::move(next);rows_.swap(rows);sources_.swap(sources);selectedVisible_=selected;
 }
 // A file check can reclassify the selected row (a hosted service checked as a third-party DLL leaves System): the selection follows it to its tab.
 void follow(const std::string& key){if(key.empty()||!startupView(view_)||selectedVisible_)return;const auto& index=data_->index[slot(view_)];const auto found=index.find(key);if(found==index.end())return;
  const auto& entry=data_->data.entries[found->second];
  const View target=systemItem(entry)?View::System:View::Locations;if(target==view_||(view_==View::Flagged&&target==View::Locations)||(target==View::System?!showWindows_:!startupItem(entry)))return;selected_[slot(target)]=key;view_=target;rebuild(data_);}
 std::optional<std::size_t> selectedPosition()const{const auto& index=data_->index[slot(view_)];const auto found=index.find(selected_[slot(view_)]);return found==index.end()?std::optional<std::size_t>{}:found->second;}
 bool startRead(View target,std::function<Inventory(const std::shared_ptr<Operation>&)> reader={}){try{
  const bool inspection=static_cast<bool>(reader);if(!reader)reader=hooks_.inventory;
  if(!reader){fail(target,Error::NotConnected);return false;}
  auto control=std::make_shared<Operation>();note(target,inspection?L"Checking the program file. Press Esc to stop.":L"Reading startup items. Press Esc to stop.");const auto generation=++generation_;
  auto pending=std::async(std::launch::async,[reader=std::move(reader),control]{Completion done;try{done.data=prepare(reader(control));}catch(const InvalidInventory&){done.error=Error::InvalidInventory;}catch(const std::bad_alloc&){done.error=Error::Allocation;}catch(...){done.error=Error::Worker;}return done;});
  jobView_=target;inspection_=inspection;kind_=Kind::Read;operation_=std::move(control);activeGeneration_=generation;work_=std::move(pending);return true;
 }catch(const std::bad_alloc&){fail(target,Error::Allocation);}catch(...){fail(target,Error::Worker);}return false;}
 template<class F> bool startAction(Kind kind,View target,F fn){try{
  auto control=std::make_shared<Operation>();note(target,L"Saving an undo record, then making the change. Press Esc to stop.");
  auto pending=std::async(std::launch::async,[fn=std::move(fn),control]{Completion done;try{done.result=fn(control);if(done.result.outcome==Outcome::AppliedVerified&&control->phase.load()!=Phase::Committing){done.result.outcome=Outcome::ChangedUnverified;done.result.detail=L"The change was made but could not be confirmed. Refresh to check.";}if(done.result.refreshed){done.data=prepare(std::move(*done.result.refreshed));done.result.refreshed.reset();}}catch(const InvalidInventory&){done.error=Error::InvalidInventory;}catch(const std::bad_alloc&){done.error=Error::Allocation;}catch(...){done.error=Error::Worker;}return done;});
  jobView_=target;kind_=kind;operation_=std::move(control);work_=std::move(pending);return true;
 }catch(const std::bad_alloc&){fail(target,Error::Allocation);}catch(...){fail(target,Error::Worker);}return false;}
public:
 explicit Controller(Hooks h={}):hooks_(std::move(h)){rebuild(prepare(supportedLocations()));}
 ~Controller(){if(busy())std::terminate();}
 bool busy()const{return work_.valid();}bool committed()const{return operation_&&operation_->phase.load()==Phase::Committing;}
 View workingView()const{return jobView_;}bool reading()const{return kind_==Kind::Read;}bool inspecting()const{return inspection_;}void recordFailure(Error e)noexcept{fail(view_,e);}
 bool refresh()noexcept{if(closing_)return false;if(busy()){queued_=true;queuedView_=view_;if(kind_==Kind::Read){++generation_;operation_->cancel();}return true;}return startRead(view_);}
 bool canInspect()const{
  if(busy()||closing_||requiresRefresh_||!selectedVisible_||!selectedPosition()||!hooks_.inspect)return false;
  const auto position=*selectedPosition();
  if(startup()){
   const auto& entry=data_->data.entries[position];
   return entry.snapshot.id.index()==0||(entry.snapshot.id.index()==3&&entry.review);
  }
  const auto& record=data_->data.recovery[position];
  return record.targetKind==0||(record.targetKind==3&&record.state==RecoveryState::Available);
 }
 bool isServiceSelection()const{
  const auto position=selectedPosition();
  if(!selectedVisible_||!position)return false;
  return view_==View::Undo?data_->data.recovery[*position].targetKind==3:data_->data.entries[*position].snapshot.id.index()==3;
 }
 bool canEnable()const{
  if(!canApply())return false;
  const auto& entry=data_->data.entries[*selectedPosition()];
  return entry.snapshot.id.index()!=3||entry.restore.has_value();
 }
 bool inspectSelected()noexcept{try{if(!canInspect())return false;const auto position=*selectedPosition();const Selection selected=startup()?Selection{data_->data.entries[position]}:Selection{data_->data.recovery[position]};auto inspect=hooks_.inspect;return startRead(view_,[inspect=std::move(inspect),selected](const std::shared_ptr<Operation>& operation){return inspect(selected,operation);});}catch(const std::bad_alloc&){fail(view_,Error::Allocation);}catch(...){fail(view_,Error::Worker);}return false;}
 bool poll()noexcept{if(!busy())return false;Completion done;const auto target=jobView_;const auto kind=kind_;const bool stale=kind==Kind::Read&&activeGeneration_!=generation_;try{if(work_.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready)return false;done=work_.get();}catch(...){done.error=Error::Worker;}
  try{if(!stale){if(kind!=Kind::Read){outcomes_[slot(target)]=done.error!=Error::None&&committed()&&done.result.outcome!=Outcome::AppliedVerified?Outcome::ChangedUnverified:done.result.outcome;if(committed()||done.result.outcome==Outcome::Partial||done.result.outcome==Outcome::ChangedUnverified)requiresRefresh_=!done.data||done.error!=Error::None||done.result.outcome==Outcome::Partial||done.result.outcome==Outcome::ChangedUnverified;}
    if(done.error!=Error::None){fail(target,done.error);if(kind!=Kind::Read&&committed())notes_[slot(target)]=L"The item may have changed and could not be verified. Check Undo history before trying again.";}
    else{if(done.data){const auto keep=selected_[slot(view_)];rebuild(std::move(done.data));reveal_.fill(false);if(kind==Kind::Read){requiresRefresh_=false;if(inspection_)follow(keep);}}if(kind==Kind::Read)note(target,inspection_?L"The program file was checked.":L"");else note(target,std::wstring(outcomeText(done.result.outcome))+(done.result.detail.empty()?L"":L" ")+done.result.detail+(requiresRefresh_?L" Refresh before the next change; the list is out of date.":L""));if(kind!=Kind::Read)tones_[slot(target)]=done.result.outcome==Outcome::AppliedVerified?1:done.result.outcome==Outcome::NoChange||done.result.outcome==Outcome::CancelledBeforeWrite?0:done.result.outcome==Outcome::Some?2:3;
     if(kind==Kind::Apply&&(done.result.outcome==Outcome::AppliedVerified||done.result.outcome==Outcome::Some||done.result.outcome==Outcome::ChangedUnverified)){remember(done.result);ticked_.clear();}}
    pendingUndo_.clear();}
  }catch(const std::bad_alloc&){fail(target,Error::Allocation);}catch(...){fail(target,Error::Worker);}
  operation_.reset();if(queued_&&!closing_){queued_=false;startRead(queuedView_);}return true;
 }
 // Undo covers the items that were really changed, as they are now. Without a fresh list there is nothing safe to undo to; Undo history still has them.
 void remember(const Result& result){undo_.clear();if(requiresRefresh_)return;
  for(auto& wish:pendingUndo_){const auto found=data_->index[0].find(wish.key);if(found==data_->index[0].end()||(result.outcome!=Outcome::AppliedVerified&&std::find(result.done.begin(),result.done.end(),wish.key)==result.done.end()))continue;
   const auto& entry=data_->data.entries[found->second];wish.after=entry.snapshot.raw;wish.afterDelay=entry.insight.delay;undo_.push_back(std::move(wish));}}
 bool cancel()noexcept{if(!busy())return false;queued_=false;if(kind_==Kind::Read){++generation_;if(inspection_)requiresRefresh_=true;}const bool stopped=operation_->cancel(),between=!stopped&&operation_->several;if(between)operation_->stopNext=true;try{note(jobView_,stopped?(inspection_?L"Stopping the file check. Please refresh before the next change.":L"Stopping. Waiting for the current step to finish."):between?L"Stopping after this item. The rest stay as they are.":L"The change has started and cannot be stopped. Waiting for it to finish.");}catch(...){fail(jobView_,Error::Allocation);}return stopped;}
 bool requestClose()noexcept{if(!busy())return true;if(closing_)return false;try{if(!hooks_.confirmClose||!hooks_.confirmClose(committed()?L"A change is in progress and cannot be stopped. Wait for it to finish, then close?":L"Stop what Fixmere Startup is doing, then close?"))return false;closing_=true;cancel();}catch(...){fail(view_,Error::Worker);}return false;}
 bool closing()const{return closing_;}
 bool readyToDestroy()const{return !busy();}
 void setView(View v){if(slot(v)>4)return;const auto old=view_;view_=v;try{rebuild(data_);}catch(...){view_=old;throw;}}View view()const{return view_;}
 void setFilter(const std::wstring& text){auto old=filters_[slot(view_)];filters_[slot(view_)]=text;try{rebuild(data_);}catch(...){filters_[slot(view_)].swap(old);throw;}}
 void showWindowsItems(bool show){const bool old=showWindows_;showWindows_=show;try{if(view_==View::System)rebuild(data_);}catch(...){showWindows_=old;throw;}}
 bool showingWindowsItems()const{return showWindows_;}
 std::size_t windowsCount()const{return data_->total[slot(View::System)];}
 std::size_t hiddenWindowsCount()const{return showWindows_?0:windowsCount();}
 void showEmpty(bool show){const bool old=showEmpty_;showEmpty_=show;try{rebuild(data_);}catch(...){showEmpty_=old;throw;}}
 void chooseSource(std::uint64_t id){const auto old=source_[slot(view_)];source_[slot(view_)]=id;try{rebuild(data_);}catch(...){source_[slot(view_)]=old;throw;}}
 std::uint64_t selectedSource()const{return source_[slot(view_)];}bool showingEmpty()const{return showEmpty_;}const std::wstring& filterText()const{return filters_[slot(view_)];}
 std::size_t visibleCount()const{return rows_.size();}std::size_t totalCount()const{return view_==View::System&&!showWindows_?0:data_->total[slot(view_)];}
 std::size_t partialCount()const{std::size_t count=0;for(const auto& s:data_->data.sources)if((s.views&(1u<<slot(view_)))&&s.state!=State::Known&&s.state!=State::Empty)++count;return count;}
 const std::vector<SourceChoice>& sources()const{return sources_;}
 void select(std::size_t row){if(row>=rows_.size())return;const auto& key=data_->keys[slot(view_)][rows_[row]];if(selected_[slot(view_)]!=key)reveal_[slot(view_)]=false;selected_[slot(view_)]=key;selectedVisible_=row;}
 const std::string& selectedKey()const{return selected_[slot(view_)];}
 std::optional<std::size_t> selectedRow()const{return selectedVisible_;}
 static std::wstring oneLine(std::wstring text){const auto end=text.find_first_of(L"\r\n");if(end!=text.npos)text.resize(end);
  if(text.rfind(L"Action type ",0)==0){const auto colon=text.find(L": ");if(colon!=text.npos)text.erase(0,colon+2);}
  if(text.size()>300){text.resize(300);text+=L'\x2026';}return text;}
 static bool disabledRaw(const Entry& e){return !startsAtSignIn(e);}
 // Ticks: items that start at sign-in and can be changed. A service is checked first, as part of the change.
 bool changeable(const Entry& e)const{return !systemItem(e)&&(actionEligible(e)||e.insight.delay||(std::holds_alternative<startup_core::ServiceId>(e.snapshot.id)&&e.review&&e.snapshot.state==State::Known&&std::get<startup_core::ServiceState>(e.snapshot.raw).start<=startup_core::Start::Disabled&&e.safety.assessment==State::Pending));}
 bool tickable(const Entry& e)const{return hooks_.settle&&startupItem(e)&&startsAtSignIn(e)&&changeable(e);}
 bool tickable(std::size_t row)const{return itemsView(view_)&&row<rows_.size()&&tickable(data_->data.entries[rows_[row]]);}
 bool ticked(std::size_t row)const{return row<rows_.size()&&itemsView(view_)&&ticked_.count(data_->keys[0][rows_[row]])!=0;}
 void tick(std::size_t row,bool on){if(!tickable(row))return;const auto& key=data_->keys[0][rows_[row]];if(on)ticked_.insert(key);else ticked_.erase(key);}
 // Only what is on screen counts: a tick in another view or behind the filter changes nothing.
 std::vector<const Entry*> chosen()const{std::vector<const Entry*> out;if(!itemsView(view_))return out;for(std::size_t r=0;r<rows_.size();++r)if(ticked(r))out.push_back(&data_->data.entries[rows_[r]]);
  if(out.empty()&&selectedVisible_)if(const auto n=selectedPosition())out.push_back(&data_->data.entries[*n]);return out;}
 std::size_t tickedCount()const{std::size_t count=0;for(std::size_t r=0;r<rows_.size();++r)count+=ticked(r);return count;}
 bool idle()const{return !busy()&&!closing_&&!requiresRefresh_;}
 bool canSettle(Wish::To to)const{const auto items=chosen();if(!idle()||!hooks_.settle||items.empty())return false;
  if(to==Wish::To::On)return items.size()==1&&(items[0]->insight.delay||(delayedService(*items[0])&&changeable(*items[0]))||(disabledRaw(*items[0])&&changeable(*items[0])&&(!std::holds_alternative<startup_core::ServiceId>(items[0]->snapshot.id)||items[0]->restore)));
  return std::all_of(items.begin(),items.end(),[&](const Entry* e){return tickable(*e);});}
 bool settle(Wish::To to,unsigned minutes=0)noexcept{const auto target=view_;try{
  if(!canSettle(to)){fail(target,Error::Refused);return false;}
  std::vector<Wish> wishes,back;std::wstring names;const auto items=chosen();
  for(const auto* e:items){Wish wish{to,identityKey(e->snapshot.id),fullName(*e),minutes,to==Wish::To::Delayed?delayRefusal(*e):std::wstring{}};
   if(wish.refused.empty()){auto before=wish;before.to=e->insight.delay||(delayedService(*e)&&to!=Wish::To::Off)?Wish::To::Delayed:entryOff(*e)?Wish::To::Off:Wish::To::On;before.minutes=e->insight.delay;back.push_back(before);names+=L"\r\n"+wish.name;}
   wishes.push_back(std::move(wish));}
  if(back.empty()){note(target,wishes[0].refused);tones_[slot(target)]=2;return false;}
  const std::wstring what=back.size()==1?L"this startup item":std::to_wstring(back.size())+L" startup items";
  const auto service=[](const Entry* e){return std::holds_alternative<startup_core::ServiceId>(e->snapshot.id);};const bool onlyServices=std::all_of(items.begin(),items.end(),service);
  const auto question=onlyServices&&to!=Wish::To::Off?(to==Wish::To::Delayed?std::wstring(back.size()==1?L"Start this service":L"Start these services")+L" shortly after Windows instead of together with it?":L"Start this service together with Windows again?"):to==Wish::To::Off?L"Turn off "+what+L"? "+(back.size()==1?L"It stays":L"They stay")+L" installed and can be turned on again here.":to==Wish::To::On?L"Start this item with Windows again?":L"Start "+what+L" "+std::to_wstring(minutes)+(minutes==1?L" minute":L" minutes")+L" after sign-in? "+(back.size()==1?L"Its":L"Their")+L" normal start is turned off and a sign-in task takes over."+(std::any_of(items.begin(),items.end(),service)?L" Services start shortly after Windows instead.":L"");
  return start(target,std::move(wishes),std::move(back),question+L"\r\n"+names);
 }catch(const std::bad_alloc&){fail(target,Error::Allocation);}catch(...){fail(target,Error::Worker);}return false;}
 // The Delay menu. minutes 0: the normal start. Windows has one fixed delay for services, so they get one line instead of three.
 struct DelayChoice {unsigned minutes=0;std::wstring label;bool now=false,ready=true;};
 std::vector<DelayChoice> delayChoices()const{const auto items=chosen();std::vector<DelayChoice> out;if(items.empty())return out;
  const bool refused=std::all_of(items.begin(),items.end(),[](const Entry* e){return !delayRefusal(*e).empty();});
  if(std::all_of(items.begin(),items.end(),[](const Entry* e){return std::holds_alternative<startup_core::ServiceId>(e->snapshot.id);}))out.push_back({1,L"Start shortly after Windows",std::all_of(items.begin(),items.end(),[](const Entry* e){return delayedService(*e);}),!refused});
  else for(const unsigned n:{1u,3u,5u})out.push_back({n,L"Start "+std::to_wstring(n)+(n==1?L" minute":L" minutes")+L" after sign-in",items.size()==1&&items[0]->insight.delay==n,!refused});
  out.push_back({0,L"No delay",false,canSettle(Wish::To::On)&&!disabledRaw(*items[0])});return out;}
 bool canRevert()const{return idle()&&itemsView(view_)&&hooks_.settle&&!undo_.empty();}
 bool revert()noexcept{const auto target=view_;try{if(!canRevert())return false;std::wstring names;auto wishes=undo_;bool any=false;
  for(auto& wish:wishes){const auto found=data_->index[0].find(wish.key);const auto* now=found==data_->index[0].end()?nullptr:&data_->data.entries[found->second];
   if(now&&wish.after&&now->snapshot.raw==*wish.after&&now->insight.delay==wish.afterDelay){any=true;names+=L"\r\n"+wish.name;}else wish.refused=L"it was changed since then, so it was left alone.";}
  if(!any){undo_.clear();note(target,L"Nothing to undo: "+std::wstring(wishes.size()==1?L"the item was":L"these items were")+L" changed since then. Undo history still has the earlier values.");tones_[slot(target)]=2;return false;}
  return start(target,std::move(wishes),{},L"Undo the last change?\r\n"+names);}catch(const std::bad_alloc&){fail(target,Error::Allocation);}catch(...){fail(target,Error::Worker);}return false;}
 bool start(View target,std::vector<Wish> wishes,std::vector<Wish> back,const std::wstring& question){
  if(!hooks_.confirm||!hooks_.confirm(question)){note(target,L"Cancelled. Nothing changed.");return false;}
  auto settle=hooks_.settle;pendingUndo_=std::move(back);return startAction(Kind::Apply,target,[settle=std::move(settle),wishes=std::move(wishes)](const std::shared_ptr<Operation>& operation){return settle(wishes,operation);});}
 // Two items that look the same ("Discord" for this user and for all users) also say where each one comes from.
 std::wstring place(const Entry& e)const{
  if(systemItem(e))return {};const auto found=data_->names.find(plainName(e.name));if(found==data_->names.end()||found->second<2)return {};
  if(const auto task=std::get_if<startup_core::TaskId>(&e.snapshot.id))return safeText(std::wstring(task->path.begin(),task->path.end()));
  const auto source=data_->sourceIndex.find(e.source);return source==data_->sourceIndex.end()?std::wstring{}:safeText(data_->data.sources[source->second].name);}
 std::wstring fullName(const Entry& e)const{const auto from=place(e);return safeText(e.name)+(from.empty()?L"":L" ("+from+L")");}
 bool detailed()const{return (selectedPosition()&&selectedVisible_)||data_->sourceIndex.count(source_[slot(view_)]);}
 const Entry* entry(std::size_t row)const{return startup()&&row<rows_.size()?&data_->data.entries[rows_[row]]:nullptr;}
 const Entry* selectedEntry()const{const auto n=selectedPosition();return startup()&&selectedVisible_&&n?&data_->data.entries[*n]:nullptr;}
 std::size_t flaggedCount()const{return data_->total[slot(View::Flagged)];}
 const startup_insight::Timing& timing()const{return data_->data.timing;}
 startup_insight::Help help()const{if(timing().error)return {};std::vector<std::uint64_t> when;for(const auto& r:data_->data.recovery)if(r.turnsOff&&(r.state==RecoveryState::Available||r.state==RecoveryState::Applied)&&r.created)when.push_back(r.created);return startup_insight::helped(timing().boots,std::move(when));}
 std::wstring effectCell(std::size_t row)const{const auto* e=entry(row);if(!e)return {};return e->insight.use?std::wstring(startup_insight::effectText(startup_insight::effect(*e->insight.use)))+L", "+startup_insight::useText(*e->insight.use):startup_insight::effectText(startup_insight::Effect::None);}
 std::wstring adviceCell(std::size_t row)const{const auto* e=entry(row);if(!e||e->insight.advice.kind==startup_insight::Kind::None)return {};return std::wstring(startup_insight::adviceText(e->insight.advice.kind))+L": "+e->insight.advice.reason;}
 // A negative tone draws plain text instead of a state chip.
 std::pair<std::wstring,int> status(std::size_t row)const{if(row>=rows_.size())return {};const auto n=rows_[row];
  if(view_==View::Undo){const auto s=data_->data.recovery[n].state;return {recoveryText(s),s==RecoveryState::Available||s==RecoveryState::Restored?1:s==RecoveryState::Incomplete||s==RecoveryState::Conflicting?2:0};}
  const auto& e=data_->data.entries[n];const bool actionable=hooks_.apply&&actionEligible(e);
  if(e.insight.returned)return {e.insight.changed?L"Came back changed":L"Starts twice",2};if(e.insight.delay)return {L"After "+std::to_wstring(e.insight.delay)+L" min",0};
  if(const auto service=std::get_if<startup_core::ServiceState>(&e.snapshot.raw)){
   if(e.snapshot.state==State::Known||e.snapshot.state==State::Unsupported||e.snapshot.state==State::Partial){
    switch(service->start){
     case startup_core::Start::Disabled:return {L"Off",actionable?0:-1};
     case startup_core::Start::Manual:return {L"Started by Windows when needed",actionable?0:-1};
     case startup_core::Start::Automatic:return {service->delayed?L"Starts shortly after sign-in":L"Starts with Windows",actionable?1:-1};
     case startup_core::Start::Boot:return {L"Starts during boot",-1};
     case startup_core::Start::System:return {L"Starts before sign-in",-1};
    }
    return {L"Start type unknown",-1};
   }
  }
  if(e.snapshot.state!=State::Known)return {e.snapshot.state==State::Unsupported?L"Read only":stateText(e.snapshot.state),-1};
  if(const auto task=std::get_if<startup_core::TaskState>(&e.snapshot.raw);task&&!task->present)return {L"Deleted",-1};
  const bool off=disabledRaw(e);
  if(systemItem(e))return {off?L"Off":L"Runs at sign-in",-1};
  return {off?L"Disabled":L"Enabled",actionable?(off?0:1):-1};
 }
 int tone(std::size_t row)const{return status(row).second;}
 // Columns: 0 name, 1 publisher (Undo: when), 2 command, 3 state.
 std::wstring cell(std::size_t row,unsigned column)const{if(row>=rows_.size())return {};const auto n=rows_[row];if(!column)return safeText(name(view_,n,*data_));if(column==3)return status(row).first;
  if(startup()){const auto& e=data_->data.entries[n];return safeText(column==1?e.company:oneLine(e.command));}
  return column==1?safeText(data_->data.recovery[n].when):std::wstring{};}
 // The list headings: Locations by kind, Undo history by state. Locations that could not be read keep their heading.
 struct RowGroup {std::wstring name,unreadableState;std::vector<std::size_t> rows;std::size_t flagged=0,unreadable=0;};
 std::vector<RowGroup> groups()const{static const wchar_t* const names[]={L"Apps for this user",L"Apps for all users",L"Startup folders",L"Services",L"Scheduled tasks",L"Other"};
  std::map<std::pair<int,std::wstring>,RowGroup> found;const auto v=slot(view_);
  const auto at=[&](int order,const std::wstring& label)->RowGroup&{auto& g=found[{order,label}];g.name=label;return g;};
  for(std::size_t r=0;r<rows_.size();++r){const auto n=rows_[r];RowGroup* g=nullptr;
   if(startup()){const auto& id=data_->data.entries[n].snapshot.id;const int order=id.index()==0?(std::get<0>(id).hive==startup_core::Hive::User?0:1):id.index()==1?2:id.index()==3?3:4;const bool look=data_->data.entries[n].insight.advice.kind==startup_insight::Kind::Look;g=view_!=View::Flagged?&at(order,names[order]):look?&at(1,L"Worth a look"):&at(0,L"Can probably go");}
   else{const auto s=data_->data.recovery[n].state;const bool open=s==RecoveryState::Available;const bool check=s==RecoveryState::Incomplete||s==RecoveryState::Conflicting;g=&at(open?0:check?1:2,open?L"Can be undone":check?L"Needs a check":L"Already done");}
   g->rows.push_back(r);if(startup()?unreadable(data_->data.entries[n].snapshot.state):status(r).second>=2)++g->flagged;}
  if(filters_[v].empty()&&view_!=View::Flagged)for(const auto& s:data_->data.sources)if(relevant(s)&&unreadable(s.state)){RowGroup* g=nullptr;
   if(startup()){const int order=s.group<5?s.group:5;g=&at(order,names[order]);}else g=&at(5,s.name);if(!g->unreadable++)g->unreadableState=stateText(s.state);}
  std::vector<RowGroup> out;for(auto& entry:found)out.push_back(std::move(entry.second));return out;}
 // Undo history has its own sources (views == 4); the startup locations only feed Startup items.
 bool startup()const{return startupView(view_);}
 bool relevant(const Source& s)const{return view_==View::System?false:view_==View::Undo?s.views==4:(s.views&1u)!=0;}
 static bool unreadable(State s){return s==State::Denied||s==State::Partial||s==State::Failed||s==State::Stale||s==State::Unsupported;}
 std::size_t unreadableCount()const{std::size_t count=0;for(const auto& s:data_->data.sources)if(relevant(s)&&unreadable(s.state))++count;return count;}
 std::wstring unreadableLocations()const{std::wstring names;for(const auto& s:data_->data.sources)if(relevant(s)&&unreadable(s.state)){if(!names.empty())names+=L", ";if(s.state==State::Partial)names+=L"part of ";names+=s.name;}return safeText(names);}
 std::size_t disabledCount()const{std::size_t count=0;for(const auto& entry:data_->data.entries)
  if((view_==View::System?showWindows_&&systemItem(entry):view_==View::Flagged?flaggedItem(entry):startupItem(entry))&&disabledRaw(entry))++count;
  return count;}
 // Banner tone for message(): 0 information, 1 done, 2 warning, 3 problem.
 int messageTone()const{return tones_[slot(view_)];}
 bool scanned()const{for(const auto& s:data_->data.sources)if(relevant(s)&&s.state==State::Pending)return false;return true;}
 std::size_t availableCount()const{std::size_t count=0;for(const auto& r:data_->data.recovery)if(r.state==RecoveryState::Available)++count;return count;}
 bool selectedIsDisabled()const{const auto n=selectedPosition();return startup()&&selectedVisible_&&n&&disabledRaw(data_->data.entries[*n]);}
 // True when a Run entry with this name already exists for this user or all users (names are not case sensitive).
 bool nameTaken(const std::wstring& name,bool allUsers)const{for(const auto& e:data_->data.entries){const auto id=std::get_if<startup_core::RegistryId>(&e.snapshot.id);if(id&&id->hive==(allUsers?startup_core::Hive::Machine:startup_core::Hive::User)&&id->key.size()>=3&&id->key.compare(id->key.size()-3,3,u"Run")==0&&CompareStringOrdinal(wide(id->name).c_str(),-1,name.c_str(),-1,TRUE)==CSTR_EQUAL)return true;}return false;}
 bool canAdd()const{return !busy()&&!closing_&&!requiresRefresh_&&itemsView(view_)&&static_cast<bool>(hooks_.add);}
 bool addItem(const NewItem& item)noexcept{try{if(!canAdd()){fail(view_,Error::NotConnected);return false;}auto add=hooks_.add;return startAction(Kind::Apply,view_,[add=std::move(add),item](const std::shared_ptr<Operation>& operation){return add(item,operation);});}catch(const std::bad_alloc&){fail(view_,Error::Allocation);}catch(...){fail(view_,Error::Worker);}return false;}
 static std::wstring dayText(std::uint64_t when){FILETIME f{static_cast<DWORD>(when),static_cast<DWORD>(when>>32)};SYSTEMTIME utc{},t{};if(!when||!FileTimeToSystemTime(&f,&utc)||!SystemTimeToTzSpecificLocalTime(nullptr,&utc,&t))return {};static const wchar_t* const months[]={L"Jan",L"Feb",L"Mar",L"Apr",L"May",L"Jun",L"Jul",L"Aug",L"Sep",L"Oct",L"Nov",L"Dec"};return std::to_wstring(t.wDay)+L" "+months[(t.wMonth-1)%12]+L" "+std::to_wstring(t.wYear);}
 static std::wstring adviceLine(const Entry& e){std::wstring out;if(!e.company.empty())out+=L" \x00B7 "+e.company;if(e.insight.advice.kind!=startup_insight::Kind::None)out+=L" \x00B7 "+std::wstring(startup_insight::adviceText(e.insight.advice.kind))+L": "+e.insight.advice.reason;
  if(e.insight.use)out+=L" \x00B7 Used "+startup_insight::amount(e.insight.use->cpuSeconds)+L" s of processor time and "+startup_insight::amount(static_cast<double>(e.insight.use->diskBytes)/1048576)+L" MB of disk, measured "+dayText(e.insight.use->when);return out;}
 void reveal(bool value){reveal_[slot(view_)]=value;}
 std::wstring details(bool forceFull=false)const{const auto position=selectedPosition();if(!position||!selectedVisible_){const auto source=data_->sourceIndex.find(source_[slot(view_)]);if(source!=data_->sourceIndex.end()){const auto& s=data_->data.sources[source->second];return safeText(s.name+L"\r\n"+stateText(s.state)+L"\r\nError: "+std::to_wstring(s.error)+L"\r\n"+s.detail+L"\r\nSelect an item to see its details.");}return L"Select a startup item to see its details.";}const auto n=*position;const bool full=forceFull||reveal_[slot(view_)];std::wstring out;
  if(startup()){const auto& e=data_->data.entries[n];out=e.name+adviceLine(e)+(e.command.empty()?L"":L"\r\nCommand: "+oneLine(e.command))+L"\r\n"+identityText(e.snapshot.id)+L"\r\nState: "+stateText(e.snapshot.state)+L"\r\nImage: "+e.image+L"\r\nCompany: "+e.company+L"\r\nArchitecture: "+e.architecture+L"\r\nSigner: "+e.signer+L"\r\nIssuer: "+e.issuer+L"\r\nSHA-256: "+e.hash+L"\r\nSize/dates: "+e.sizeDates+L"\r\n"+e.inspection;if(full)out+=L"\r\nCommand: "+e.command+L"\r\n"+e.detail+L"\r\n"+e.inspectionValues+L"\r\n"+rawText(e.snapshot.raw);else out+=L"\r\nThe stored values are hidden. Choose More, then Show values.";}
  else{const auto& r=data_->data.recovery[n];out=r.name+L"\r\n"+recoveryText(r.state)+L"\r\n"+r.when+L"\r\n"+r.inspection;if(full)out+=L"\r\nBefore: "+r.before+L"\r\nAfter: "+r.after+L"\r\n"+r.detail+L"\r\n"+r.inspectionValues;else out+=L"\r\nThe before and after values are hidden. Choose More, then Show values.";}return safeText(out);
 }
 bool copy()noexcept{try{if(!selectedVisible_||!selectedPosition()||!hooks_.clipboard)return false;return hooks_.clipboard(details(true)+L"\r\n\r\nView status: "+message());}catch(...){fail(view_,Error::Worker);return false;}}
 bool openLocation()noexcept{try{const auto n=selectedPosition();if(!n||!hooks_.openLocation||view_==View::Undo)return false;const auto path=data_->data.entries[*n].image;return !path.empty()&&hooks_.openLocation(path);}catch(...){fail(view_,Error::Worker);return false;}}
 bool action(startup_core::Action action,startup_core::Start start=startup_core::Start::Manual,bool delayed=false)noexcept{const auto target=view_;try{
  const auto n=selectedPosition();if(busy()||closing_||requiresRefresh_||!startup()||!selectedVisible_||!n||!hooks_.apply){fail(target,Error::NotConnected);return false;}const auto& e=data_->data.entries[*n];if(!actionEligible(e)){fail(target,Error::Refused);return false;}const auto wanted=intended(e,action,start,delayed);if(!wanted){fail(view_,Error::Refused);return false;}
  auto planned=startup_core::plan(e.snapshot,action,*wanted,e.safety);if(planned.decision==startup_core::Decision::NoChange){note(view_,L"Already in that state. Nothing changed.");return false;}if(!planned.plan){fail(view_,Error::Refused);return false;}
  const auto review=e.review;
  const auto question=action==startup_core::Action::DeleteEntry?L"Delete this startup item? The program itself stays installed. Undo history can bring the item back.\r\n\r\n"+safeText(e.name+(e.command.empty()?L"":L"\r\nCommand: "+oneLine(e.command))):L"Change this startup item? An undo record is saved first.\r\n"+details(true);
  if(!hooks_.confirm||!hooks_.confirm(question)){note(view_,L"Cancelled. Nothing changed.");return false;}
  auto apply=hooks_.apply;const auto plan=*planned.plan;return startAction(Kind::Apply,target,[apply=std::move(apply),plan,review](const std::shared_ptr<Operation>& operation){return apply(plan,review,operation);});
 }catch(const std::bad_alloc&){fail(target,Error::Allocation);}catch(...){fail(target,Error::Worker);}return false;}
 bool canReconcile()const{const auto position=selectedPosition();return !busy()&&!closing_&&view_==View::Undo&&selectedVisible_&&position&&hooks_.reconcile&&data_->data.recovery[*position].targetKind<=3;}
 bool reconcile()noexcept{try{if(!canReconcile())return false;const auto selected=data_->data.recovery[*selectedPosition()];if(!hooks_.confirm||!hooks_.confirm(L"Check the item as it is now and update this history entry? The saved value is not applied again.\r\n\r\n"+selected.name+L"\r\n"+selected.when))return false;auto reconcile=hooks_.reconcile;return startAction(Kind::Reconcile,view_,[reconcile=std::move(reconcile),selected](const std::shared_ptr<Operation>& operation){return reconcile(selected,operation);});}catch(const std::bad_alloc&){fail(view_,Error::Allocation);}catch(...){fail(view_,Error::Worker);}return false;}
 bool undo()noexcept{const auto target=view_;try{const auto n=selectedPosition();if(!canUndo()||!n){fail(target,Error::Refused);return false;}const auto record=data_->data.recovery[*n];const auto prompt=record.resolveCopy?L"Finish this interrupted startup change? Fixmere keeps the verified original or completes the restore before removing the extra copy.\r\n":L"Undo this change? This only works if the item still matches what Fixmere saved.\r\n";if(!hooks_.confirm||!hooks_.confirm(prompt+(L"\r\n"+record.name)+L"\r\n"+record.when)){note(target,L"Cancelled. Nothing changed.");return false;}auto restore=hooks_.restore;return startAction(Kind::Undo,target,[restore=std::move(restore),record](const std::shared_ptr<Operation>& operation){return restore(record,operation);});}catch(const std::bad_alloc&){fail(target,Error::Allocation);}catch(...){fail(target,Error::Worker);}return false;}
 Error error(View v)const{return errors_[slot(v)];}
 std::wstring message()const{const auto e=error(view_);std::wstring text=notes_[slot(view_)];if(e==Error::NotConnected)text=L"Fixmere Startup is not connected to Windows. Nothing was read or changed.";else if(e==Error::InvalidInventory)text=L"The startup list came back inconsistent, so the previous list was kept. Try Refresh.";else if(e==Error::Refused)text=L"This item cannot be changed here. Nothing changed.";else if(e==Error::Worker||e==Error::Allocation)text=L"That did not work and the previous list was kept. "+text+L" Try again, or check Undo history if a change had started.";return safeText(text);}
 bool canApply()const{const auto n=selectedPosition();if(busy()||closing_||requiresRefresh_||!startup()||!selectedVisible_||!n||!hooks_.apply)return false;return actionEligible(data_->data.entries[*n]);}
 bool isCopyResolution()const{const auto n=selectedPosition();return view_==View::Undo&&n&&data_->data.recovery[*n].resolveCopy;}
 bool canUndo()const{const auto n=selectedPosition();return !busy()&&!closing_&&!requiresRefresh_&&view_==View::Undo&&selectedVisible_&&n&&hooks_.restore&&(data_->data.recovery[*n].resolveCopy||(data_->data.recovery[*n].state==RecoveryState::Available&&data_->data.recovery[*n].restoreReady));}
 std::optional<Outcome> outcome(View v)const{return outcomes_[slot(v)];}
 std::optional<std::size_t> selectedKind()const{const auto n=selectedPosition();if(!startup()||!selectedVisible_||!n)return {};return data_->data.entries[*n].snapshot.id.index();}
 bool canDelete()const{if(!canApply()||data_->data.entries[*selectedPosition()].insight.delay)return false;const auto& raw=data_->data.entries[*selectedPosition()].snapshot.raw;if(const auto t=std::get_if<startup_core::TaskState>(&raw))return t->canRestoreWithoutSecret;if(const auto r=std::get_if<startup_core::RegistryState>(&raw))return r->present; /* an item that is off has no entry left to delete */ return raw.index()!=3;}
 bool hasClipboard()const{return static_cast<bool>(hooks_.clipboard);}bool hasLocation()const{return static_cast<bool>(hooks_.openLocation)&&selectedVisible_&&view_!=View::Undo;}
 bool revealed()const{return reveal_[slot(view_)];}
};
}
