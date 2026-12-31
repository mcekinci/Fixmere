// Fixmere Apps: commands, sets, installed names and the window. Opens no page, writes only its own test file.
#define FIXMERE_APPS_TEST
#include "../src/fixmere_apps.cpp"
#include <iostream>
#include <set>
int main(){
 int failures=0;const auto check=[&](bool ok,const char* what){if(!ok){std::cerr<<"FAIL "<<what<<"\n";++failures;}};
 // Every ID ends up in a command window, so each must be plain.
 std::set<std::wstring> ids;for(auto& a:apps){check(a.id[0]&&std::wstring(a.id).find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_+")==std::wstring::npos,"plain ID");check(ids.insert(lower(a.id)).second,"ID once");check(a.category>=0&&a.category<int(categories.size()),"category");}
 check(apps.size()==273&&std::count_if(apps.begin(),apps.end(),[](const App& a){return a.page!=nullptr;})==1,"272 WinGet apps and one page");
 for(auto& q:quickPicks())for(auto id:q.ids)check(indexOf(id)>=0,"quick pick is in the list");
 Selection two;two.set(size_t(indexOf(L"7zip.7zip")));two.set(size_t(indexOf(L"9NKSQGP7F2NH")));const auto text=commands(two);
 check(text.find(L"winget install --id \"7zip.7zip\" --source winget --exact --silent --accept-package-agreements --accept-source-agreements --disable-interactivity")!=std::wstring::npos,"command");
 check(text.find(L"\"9NKSQGP7F2NH\" --source msstore")!=std::wstring::npos&&std::count(text.begin(),text.end(),L'\n')==1&&text.back()==L'y',"one line each, none at the end");
 Selection page;for(size_t i=0;i<apps.size();++i)if(apps[i].page)page.set(i);check(commands(page).empty()&&writeSet(page).find(L"PixelPerch")==std::wstring::npos,"a page is never a command");
 // Sets: a hostile file can only name apps Fixmere knows.
 const auto back=readSet(L"\xFEFF"+writeSet(two));check(back.chosen==two&&!back.skipped,"set round trip");
 const auto bad=readSet(L"7ZIP.7zip\n\n# note\n7zip.7zip; calc\n\"7zip.7zip\"\n--version\nPixelPerch\n"+std::wstring(5000,L'a')+L"\nGit.Git & calc");check(bad.chosen.count()==1&&bad.skipped==6,"unknown lines are skipped");
 {std::wstring many;for(int i=0;i<10000;++i)many+=L"x\r\n";check(readSet(many).skipped==10000&&readSet(L"").chosen.none(),"long and empty files");}
 // Installed: exact names after the version and brackets are gone.
 const auto has=[](const wchar_t* program,const wchar_t* id){return installed({program})[size_t(indexOf(id))];};
 check(has(L"7-Zip 24.09 (x64)",L"7zip.7zip")&&has(L"Mozilla Firefox (x64 en-US)",L"Mozilla.Firefox")&&has(L"VLC media player",L"VideoLAN.VLC")&&has(L"Google Chrome",L"Google.Chrome")&&has(L"Notepad++ (64-bit x64)",L"Notepad++.Notepad++"),"known names");
 check(!has(L"GitHub Desktop",L"Git.Git")&&!has(L"Chrome Remote Desktop Host",L"Google.Chrome")&&!has(L"Mozilla Maintenance Service",L"Mozilla.Firefox")&&installed({L"",L"(x64)",L"1.2.3"}).none(),"others are not guessed");
 check(has(L"Python 3.14.11 (64-bit)",L"Python.Python.3.14")&&!has(L"Python 3.10.11 (64-bit)",L"Python.Python.3.14")&&!has(L"Python Launcher",L"Python.Python.3.14")&&has(L"WinRAR 7.10 (64-bit)",L"RARLab.WinRAR")&&has(L"Microsoft.WindowsTerminal",L"Microsoft.WindowsTerminal"),"a version in the app's name counts, Store packages by ID");
 check(has(L"HWiNFO\u00AE 64",L"REALiX.HWiNFO")&&has(L"PuTTY release 0.85 (64-bit)",L"PuTTY.PuTTY"),"trade marks and the word release do not hide an app");
 // The window.
 CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&controls);
 WNDCLASSW c{};c.hInstance=GetModuleHandleW(nullptr);c.lpfnWndProc=proc;c.lpszClassName=L"FixmereAppsTest";RegisterClassW(&c);HWND w=CreateWindowExW(0,c.lpszClassName,L"Apps test",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,1180,820,nullptr,nullptr,c.hInstance,nullptr);check(w!=nullptr,"window");
 const auto press=[&](int id){SendMessageW(w,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),0);};const auto textOf=[](HWND h){std::wstring s(size_t(GetWindowTextLengthW(h)),L'\0');GetWindowTextW(h,s.data(),int(s.size())+1);return s;};const auto visible=[](HWND h){return (GetWindowLongW(h,GWL_STYLE)&WS_VISIBLE)!=0;};
 check(app.logos!=nullptr,"logos load");check(ListView_GetItemCount(app.list)==273&&!IsWindowEnabled(app.copy)&&!IsWindowEnabled(app.save),"all apps, nothing to copy");
 const auto rowOf=[&](const wchar_t* id){for(int i=0;i<ListView_GetItemCount(app.list);++i)if(!wcscmp(apps[size_t(appAt(i))].id,id))return i;return -1;};
 toggle(rowOf(L"7zip.7zip"));check(count()==1&&ListView_GetCheckState(app.list,rowOf(L"7zip.7zip"))&&IsWindowEnabled(app.copy)&&textOf(app.commands)==commands(app.chosen),"tick shows the command");
 ListView_SetCheckState(app.list,rowOf(L"PixelPerch"),TRUE);check(count()==1&&!(ListView_GetItemState(app.list,rowOf(L"PixelPerch"),LVIS_STATEIMAGEMASK)),"a page has no tick box");
 press(QuickId);check(count()==7&&app.note.find(L"Added 6 apps from Fresh PC")==0,"quick pick adds");press(QuickId);check(count()==7&&app.note.find(L"already")!=std::wstring::npos,"again changes nothing");
 SetWindowTextW(app.search,L"firefox");check(ListView_GetItemCount(app.list)>=2&&ListView_GetItemCount(app.list)<10&&count()==7,"search keeps the selection");SetWindowTextW(app.search,L"zzzz");check(ListView_GetItemCount(app.list)==0&&visible(app.nothing),"no match is told");SetWindowTextW(app.search,L"");
 check(ListView_GetCheckState(app.list,rowOf(L"Google.Chrome")),"ticks come back");SendMessageW(app.categories,LB_SETCURSEL,1,0);SendMessageW(w,WM_COMMAND,MAKEWPARAM(CategoryId,LBN_SELCHANGE),0);check(ListView_GetItemCount(app.list)==std::count_if(apps.begin(),apps.end(),[](const App& a){return a.category==0;}),"category");
 app.copied=true;sync();check(visible(app.steps)&&!visible(app.commands)&&textOf(app.copy)==L"Copy again","steps after copying");
 {wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);const auto file=std::wstring(temp)+L"FixmereAppsSave-"+std::to_wstring(GetCurrentProcessId())+L".txt";app.copied=true;sync();check(writeSetTo(file)&&app.copied&&visible(app.steps)&&textOf(app.summary).find(L"Set saved: FixmereAppsSave-")!=std::wstring::npos&&textOf(app.summary).find(L"ready to paste")!=std::wstring::npos,"saving a set keeps the paste steps");DeleteFileW(file.c_str());}
 for(int width:{900,1000,1180,1600})for(int height:{500,640,900})for(bool copied:{false,true}){app.copied=copied;SetWindowPos(w,nullptr,0,0,ui::d(width),ui::d(height),SWP_NOMOVE|SWP_NOZORDER);sync();RECT all{};GetClientRect(w,&all);std::vector<std::pair<HWND,RECT>> seen;
  for(HWND h=GetWindow(w,GW_CHILD);h;h=GetWindow(h,GW_HWNDNEXT))if(visible(h)&&h!=app.nothing)seen.push_back({h,ui::inParent(h)});
  for(size_t i=0;i<seen.size();++i){const RECT r=seen[i].second;check(r.left>=0&&r.top>=0&&r.right<=all.right&&r.bottom<=all.bottom,"inside the window");for(size_t j=i+1;j<seen.size();++j){RECT x{};if(IntersectRect(&x,&r,&seen[j].second)){check(false,"controls overlap");std::wcerr<<width<<L"x"<<height<<L" "<<textOf(seen[i].first).substr(0,30)<<L" / "<<textOf(seen[j].first).substr(0,30)<<L"\n";}}}}
 {wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);const auto file=std::wstring(temp)+L"FixmereAppsTest-"+std::to_wstring(GetCurrentProcessId())+L".txt";check(atomic_text_save::save(file,writeSet(two)+L"Unknown.App\r\n"),"save");openSet(file);check(app.chosen==two&&app.note.find(L"Skipped 1 line")!=std::wstring::npos,"open a saved set");DeleteFileW(file.c_str());}
 {static std::wstring file,params;const auto real=ui::shellRun;ui::shellRun=[](SHELLEXECUTEINFOW& s){file=s.lpFile?s.lpFile:L"";params=s.lpParameters?s.lpParameters:L"";return true;};const std::wstring address=L"https://example.com/";
  check(openUrl(address.c_str())&&(ui::elevated()?file==ui::explorerPath()&&params==L"\""+address+L"\"":file==address),"as administrator a page opens through Explorer");ui::shellRun=real;}
 press(ClearId);check(count()==0&&!IsWindowEnabled(app.clear),"clear");
 DestroyWindow(w);CoUninitialize();std::cout<<(failures?"FAILED\n":"PASS Fixmere Apps\n");return failures?1:0;}
