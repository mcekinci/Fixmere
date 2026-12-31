#pragma once
#include "../ui/controller.hpp"
#include "../recovery/recovery_store.hpp"
namespace startup_sources {
struct History {startup_core::State state=startup_core::State::Pending;DWORD error=0;startup_recovery::Ledger ledger;startup_recovery::Policy policy;std::shared_ptr<const startup_recovery::StoreSnapshot> reviewed;std::optional<startup_recovery::FileIdentity> missingParent;};
inline std::wstring historyTime(std::uint64_t value){FILETIME file{static_cast<DWORD>(value),static_cast<DWORD>(value>>32)};SYSTEMTIME utc{},time{};if(!FileTimeToSystemTime(&file,&utc)||!SystemTimeToTzSpecificLocalTime(nullptr,&utc,&time))return L"Invalid recorded time ("+std::to_wstring(value)+L")";wchar_t text[40]{};swprintf_s(text,L"%04u-%02u-%02u %02u:%02u",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute);return text;}
inline void appendHistory(startup_ui::Inventory& data,const History& history,std::uint64_t sourceId=16,const std::wstring& name=L"Recovery history"){
 using startup_core::State;using startup_recovery::Stage;
 auto source=std::find_if(data.sources.begin(),data.sources.end(),[sourceId](const startup_ui::Source& s){return s.id==sourceId;});
 if(source==data.sources.end()){data.sources.push_back({sourceId,name,L"Not read",State::Pending,4,0});source=std::prev(data.sources.end());}
 std::vector<startup_ui::Recovery> rows;std::map<std::string,std::size_t> applied;
 auto state=history.state;DWORD error=history.error;
 if(state==State::Known||state==State::Empty){
  bool valid=history.ledger.records.size()<=startup_recovery::maxRecords&&(history.ledger.records.empty()||history.ledger.generation);
  std::set<startup_recovery::Id> ids;
  for(const auto& record:history.ledger.records){
   if(!startup_recovery::codec::valid(record)||!startup_recovery::storage::target(record.plan.expected.id,history.policy)||!ids.insert(record.id).second){valid=false;break;}
   startup_ui::Recovery row;row.id=rows.size()+1;row.token=record.id;row.targetKind=record.plan.expected.id.index();row.revision=history.ledger.generation;row.source=sourceId;
   switch(record.plan.action){case startup_core::Action::Disable:row.name=L"Disable entry";break;case startup_core::Action::Enable:row.name=record.plan.expected.id.index()==0?L"Add startup item":L"Enable entry";break;case startup_core::Action::DeleteEntry:row.name=L"Delete entry";break;default:row.name=L"Change service start type";}
   // Name the item, as the list shows it: the value name, file or task name, or service key.
   row.name+=L": "+std::visit([](const auto& id){using T=std::decay_t<decltype(id)>;
    if constexpr(std::is_same_v<T,startup_core::RegistryId>)return startup_ui::wide(id.name);
    else if constexpr(std::is_same_v<T,startup_core::ServiceId>)return startup_ui::wide(id.key);
    else return startup_ui::wide(id.path.substr(id.path.find_last_of(u'\\')+1));},record.plan.expected.id);
   constexpr std::size_t preview=4096; // a Startup folder entry can be megabytes: history shows the first bytes, restore uses the recorded bytes
   row.before=startup_ui::rawText(record.plan.expected.raw,preview);row.after=record.after?startup_ui::rawText(record.after->raw,preview):L"No verified after-state recorded. Intended state:\r\n"+startup_ui::rawText(record.plan.intended,preview);
   row.when=historyTime(record.created);row.created=record.created;row.turnsOff=record.plan.action==startup_core::Action::Disable;row.detail=startup_ui::identityText(record.plan.expected.id)+L"\r\nRecord identity: "+startup_ui::hexBytes({record.id.begin(),record.id.end()})+L"\r\nUpdated: "+historyTime(record.updated)+L"\r\nRecorded Windows error: "+std::to_wstring(record.error)+L"\r\nThe source must be rechecked before any restore; history alone does not authorize a change.";
   switch(record.stage){case Stage::AppliedVerified:case Stage::AppliedPartial:row.state=startup_ui::RecoveryState::Available;break;case Stage::NotApplied:row.state=startup_ui::RecoveryState::NotApplied;break;case Stage::Undone:row.state=startup_ui::RecoveryState::Restored;break;case Stage::Conflict:case Stage::UndoConflict:row.state=startup_ui::RecoveryState::Conflicting;break;default:row.state=startup_ui::RecoveryState::Incomplete;}
   /* the same item was changed again later: restoring this older record could put an old command back */
   if(row.state==startup_ui::RecoveryState::Available){const auto [last,fresh]=applied.emplace(startup_ui::identityKey(record.plan.expected.id),rows.size());if(!fresh){rows[last->second].state=startup_ui::RecoveryState::Applied;rows[last->second].detail+=L"\r\nA later change to the same item is still in place. Undo that one first.";last->second=rows.size();}}
   rows.push_back(std::move(row));
  }
  if(valid)state=rows.empty()?State::Empty:State::Known;else{state=State::Failed;error=ERROR_INVALID_DATA;rows.clear();}
 }
 data.recovery.erase(std::remove_if(data.recovery.begin(),data.recovery.end(),[sourceId](const startup_ui::Recovery& row){return row.source==sourceId;}),data.recovery.end());
 data.recovery.insert(data.recovery.end(),std::make_move_iterator(rows.begin()),std::make_move_iterator(rows.end()));
 source->state=state;source->error=error;source->views=4;source->detail=state==State::Known?L"Validated recorded outcomes. Current sources have not been rechecked for restore.":state==State::Empty?L"Protected recovery history was checked; no records exist.":L"Recovery history could not be fully checked. No restore is available from this result.";
}
}
