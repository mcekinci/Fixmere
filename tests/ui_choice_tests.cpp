#include "../src/ui_choice.hpp"
#include <cstdio>
#include <functional>
#pragma comment(lib,"oleacc.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"oleaut32.lib")
// Opens the real choice window and answers it from a timer, the way a person would: with keys, clicks, Esc and the X.
static int failures=0;static void check(bool ok,const char* what){if(!ok){++failures;std::printf("FAIL %s\n",what);}}
static HWND host=nullptr;static std::function<void(HWND)> act;static int stage=0;
static HWND lastTo=nullptr;static WPARAM lastKey=0;static void key(HWND w,WPARAM k);
static HWND dialogWindow(){return FindWindowW(L"FixmereChoice",nullptr);}
static void CALLBACK later(HWND,UINT,UINT_PTR id,DWORD){const HWND w=dialogWindow();if(!w||!IsWindowVisible(w))return;if(++stage>200){std::puts("FAIL the window did not close");std::exit(1);}if(stage==2){lastTo=nullptr;act(w);}else if(stage%30==0&&lastTo&&IsWindow(lastTo)){SetActiveWindow(w);SetFocus(lastTo);key(lastTo,lastKey);} /* the press was lost to another window: press again */(void)id;}
static int show(const TASKDIALOGCONFIG& c,const ui::ChoiceLook& look,std::function<void(HWND)> what,BOOL* tick=nullptr){act=std::move(what);stage=0;const auto t=SetTimer(nullptr,0,30,later);const int r=ui::askChoice(c,look,tick);KillTimer(nullptr,t);return r;}
static ui::choice::State& state(HWND w){return *ui::choice::of(w);}
// Another test can take the active window at any time; the choice window then keeps its place in state().focus.
static HWND focused(HWND w){return GetActiveWindow()==w?GetFocus():state(w).focus;}
static void key(HWND w,WPARAM k){lastTo=w;lastKey=k;PostMessageW(w,WM_KEYDOWN,k,1);PostMessageW(w,WM_KEYUP,k,LPARAM(0xC0000001));}
static std::wstring spoken(HWND w){std::wstring s;IAccessible* a=nullptr;if(SUCCEEDED(AccessibleObjectFromWindow(w,DWORD(OBJID_CLIENT),IID_PPV_ARGS(&a)))){VARIANT self{};self.vt=VT_I4;BSTR n=nullptr;if(SUCCEEDED(a->get_accName(self,&n))&&n){s=n;SysFreeString(n);}a->Release();}return s;}
static HRESULT WINAPI stand(const TASKDIALOGCONFIG* c,int* pressed,int*,BOOL* tick){*pressed=c->pButtons[1].nButtonID;if(tick)*tick=TRUE;return S_OK;}
// Every card is inside the page, below the one before it and tall enough for its own text.
static bool stacked(HWND w){auto& s=state(w);RECT v{};GetClientRect(s.view,&v);LONG last=0;for(auto& i:s.items){const RECT r=ui::inParent(i.w);if(r.top+s.scroll<last||r.left<0||r.right>v.right)return false;HDC dc=GetDC(i.w);const int need=ui::choice::content(dc,s,i,RECT{0,0,r.right-r.left,0},false);ReleaseDC(i.w,dc);if(r.bottom-r.top<need)return false;last=r.bottom+s.scroll;}return true;}
int main(){const HANDLE turn=CreateMutexW(nullptr,FALSE,L"FixmereChoiceTest");WaitForSingleObject(turn,60000); /* the X64 and X86 tests need the keyboard focus, so one runs after the other; Windows frees it at exit */
 ui::awareness();CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_STANDARD_CLASSES};InitCommonControlsEx(&cc);
 WNDCLASSW k{};k.lpfnWndProc=DefWindowProcW;k.hInstance=GetModuleHandleW(nullptr);k.lpszClassName=L"ChoiceHost";RegisterClassW(&k);host=CreateWindowW(L"ChoiceHost",L"Host",WS_OVERLAPPEDWINDOW|WS_VISIBLE,60,60,900,640,nullptr,nullptr,k.hInstance,nullptr);
 const HWND edit=CreateWindowW(L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,80,24,host,nullptr,k.hInstance,nullptr);
 TASKDIALOG_BUTTON two[]={{1001,L"First\nIts own line"},{1002,L"Second\nAnother line"}};
 TASKDIALOGCONFIG c{};c.cbSize=sizeof(c);c.hwndParent=host;c.dwFlags=TDF_ALLOW_DIALOG_CANCELLATION|TDF_USE_COMMAND_LINKS;c.pszWindowTitle=L"Fixmere";c.pszMainInstruction=L"Which one?";c.pszContent=L"Some help";c.cButtons=2;c.pButtons=two;c.nDefaultButton=1002;
 ui::ChoiceLook look;look.cards={{1001,0xE774,L"Recommended",L"",L"D:\\Fixmere\\Fixmere-Data\\Drivers\\Network",L"Fits",L"248.6 MB",L"space needed"},{1002,0xE7B8}};look.share=.5;look.done=L"2 of 4 ready";look.left=L"2 not downloaded";look.foot=L"From Microsoft's Update Catalog";
 // Before ui::init there are no fonts: Windows' own dialog is asked for, here through the seam.
 {const auto real=ui::taskDialog;ui::taskDialog=stand;BOOL t=FALSE;check(ui::askChoice(c,look,&t)==1002&&t,"a replaced dialog still gets the question and its tick box");ui::taskDialog=real;}
 for(const UINT dpi:{96u,144u,192u,240u}){ui::init(host,dpi);SetFocus(edit);
  check(show(c,look,[&](HWND w){check(!IsWindowEnabled(host),"the owner waits");check(state(w).focus==state(w).items[1].w&&focused(w)==state(w).items[1].w,"the default choice has the focus");check(stacked(w),"cards are stacked and hold their text");RECT r{},work{};GetWindowRect(w,&r);ui::workArea(host,work);check(r.left>=work.left&&r.top>=work.top&&r.right<=work.right&&r.bottom<=work.bottom,"the window fits the screen");key(focused(w),VK_RETURN);})==1002,"Enter picks the focused choice");
  check(IsWindowEnabled(host)&&(GetActiveWindow()!=host||GetFocus()==edit),"the owner and its focus come back");
  check(show(c,look,[](HWND w){key(focused(w),VK_UP);PostMessageW(w,WM_NULL,0,0);act=[](HWND){};SetTimer(w,77,60,[](HWND h,UINT,UINT_PTR id,DWORD){KillTimer(h,id);check(focused(h)==state(h).items[0].w,"an arrow key moves to the other choice and picks nothing");key(focused(h),VK_SPACE);});})==1001,"Space picks the focused choice");
  check(show(c,look,[](HWND w){SendMessageW(state(w).items[0].w,BM_CLICK,0,0);})==1001,"a click picks at once");
  check(show(c,look,[](HWND w){key(focused(w),VK_ESCAPE);})==IDCANCEL,"Esc cancels");
  check(show(c,look,[](HWND w){PostMessageW(w,WM_CLOSE,0,0);})==IDCANCEL,"X cancels");
  check(show(c,look,[](HWND w){SendMessageW(state(w).cancel,BM_CLICK,0,0);})==IDCANCEL,"Cancel cancels");}
 check(show(c,look,[](HWND w){const auto s=spoken(state(w).items[0].w);for(auto* part:{L"First",L"Recommended",L"Its own line",L"D:\\Fixmere",L"248.6 MB",L"Fits"})check(s.find(part)!=s.npos,"screen readers get the whole card");PostMessageW(w,WM_CLOSE,0,0);})==IDCANCEL,"named");
 // A choice that cannot be taken: no focus, no click; with it as the default, Cancel has the focus.
 {auto blocked=look;blocked.cards[1].enabled=false;blocked.cards[1].state=L"Not enough space";blocked.cards[1].level=3;check(show(c,blocked,[](HWND w){auto& s=state(w);check(!IsWindowEnabled(s.items[1].w)&&focused(w)==s.cancel,"a blocked default leaves the focus on Cancel");PostMessageW(s.items[1].w,WM_LBUTTONDOWN,0,MAKELPARAM(9,9));PostMessageW(s.items[1].w,WM_LBUTTONUP,0,MAKELPARAM(9,9));SetTimer(w,77,80,[](HWND h,UINT,UINT_PTR id,DWORD){KillTimer(h,id);check(!state(h).done,"a blocked choice cannot be clicked");PostMessageW(h,WM_CLOSE,0,0);});})==IDCANCEL,"blocked");}
 // The tick box, off and on.
 {auto t=c;t.pszVerificationText=L"Keep it";BOOL tick=TRUE;check(show(t,{},[](HWND w){SendMessageW(state(w).items[0].w,BM_CLICK,0,0);},&tick)==1001&&!tick,"the tick box starts off");t.dwFlags|=TDF_VERIFICATION_FLAG_CHECKED;check(show(t,{},[](HWND w){SendMessageW(state(w).items[0].w,BM_CLICK,0,0);},&tick)==1001&&tick,"the tick box can start on");
  t.dwFlags&=~TDF_VERIFICATION_FLAG_CHECKED;check(show(t,{},[](HWND w){SendMessageW(state(w).tick,BM_CLICK,0,0);SendMessageW(state(w).items[1].w,BM_CLICK,0,0);},&tick)==1002&&tick,"a tick is returned");}
 // Thirty rows: the page scrolls, the last card can be reached and is fully in view.
 {std::vector<std::wstring> names;for(int i=0;i<30;++i)names.push_back(L"Driver "+std::to_wstring(i)+L"\n1.2.3  |  2026-12-24  |  a long line of text that has to wrap inside the card on a small screen");std::vector<TASKDIALOG_BUTTON> many;for(int i=0;i<30;++i)many.push_back({2000+i,names[size_t(i)].c_str()});auto t=c;t.cButtons=30;t.pButtons=many.data();t.nDefaultButton=IDCANCEL;ui::init(host,192);
  check(show(t,{},[](HWND w){auto& s=state(w);check(s.range>0&&s.scroll==0,"a long list scrolls and starts at the top");check(focused(w)==s.cancel,"a long list starts with the focus on Cancel");SetFocus(s.items[29].w);RECT v{};GetClientRect(s.view,&v);const RECT r=ui::inParent(s.items[29].w);check(r.top>=0&&r.bottom<=v.bottom,"the focused card is in view");check(stacked(w),"cards keep their place while scrolled");
   SetFocus(s.items[0].w);check(ui::inParent(s.items[0].w).top>=0,"back to the first card");SendMessageW(s.view,WM_VSCROLL,SB_BOTTOM,0);check(s.scroll==s.range,"the scroll bar reaches the end");PostMessageW(w,ui::choice::Relayout,0,0);SetTimer(w,77,60,[](HWND h,UINT,UINT_PTR id,DWORD){KillTimer(h,id);check(stacked(h),"a new layout keeps the place");SendMessageW(state(h).items[29].w,BM_CLICK,0,0);});})==2029,"the last of thirty can be picked");}
 // Several choices: a click ticks, Select all follows and leads, a blocked card stays out, and only the button ends it.
 {auto many=look;many.cards.push_back({1003,0xE896});many.cards[2].enabled=false;std::vector<int> got;many.picked=&got;many.action=[](const std::vector<int>& ids){return ids.empty()?std::wstring(L"Download"):L"Download "+std::to_wstring(ids.size());};
  TASKDIALOG_BUTTON three[]={{1001,L"First"},{1002,L"Second"},{1003,L"Third"}};auto t=c;t.cButtons=3;t.pButtons=three;t.pszVerificationText=L"Select all";
  check(show(t,many,[](HWND w){auto& s=state(w);const auto click=[](HWND b){SendMessageW(b,BM_CLICK,0,0);};const auto all=[&s]{return SendMessageW(s.tick,BM_GETCHECK,0,0)==BST_CHECKED;};const auto label=[&s]{wchar_t x[64]{};GetWindowTextW(s.go,x,64);return std::wstring(x);};
   check(!IsWindowEnabled(s.go)&&!all()&&label()==L"Download","nothing is ticked at first");click(s.items[0].w);check(!s.done&&s.items[0].on&&IsWindowEnabled(s.go)&&label()==L"Download 1"&&spoken(s.items[0].w).find(L"Selected")!=std::wstring::npos,"a click ticks and does not close");
   click(s.items[0].w);check(!s.items[0].on&&!IsWindowEnabled(s.go),"a second click takes the tick away");click(s.items[0].w);click(s.items[1].w);check(all(),"all possible cards ticked: Select all is on");click(s.tick);check(!s.items[0].on&&!s.items[1].on,"Select all off clears");click(s.tick);check(s.items[0].on&&s.items[1].on&&!s.items[2].on,"Select all leaves a blocked card out");click(s.items[0].w);check(!all(),"one tick less: Select all is off");
   RECT go{},no{},foot{};GetWindowRect(s.go,&go);GetWindowRect(s.cancel,&no);GetWindowRect(GetDlgItem(w,ui::choice::About),&foot);check(go.right<=no.left&&foot.right<=go.left,"the buttons and the foot line do not overlap");click(s.go);})==IDOK&&got==std::vector<int>{1002},"the button returns the ticked choices");
  got.clear();check(show(t,many,[](HWND w){SendMessageW(state(w).items[0].w,BM_CLICK,0,0);key(focused(w),VK_ESCAPE);})==IDCANCEL&&got.empty(),"Esc returns none of them");}
 // Words added one by one, so the text wraps at every width: a small question never gets a scroll bar.
 ui::init(host,96);{std::wstring line=L"First\nDrive and graphics temperatures";int bars=0;for(int i=0;i<12;++i){line+=L" more";TASKDIALOG_BUTTON b[]={{1001,line.c_str()},{1002,L"Second"}};auto t=c;t.pButtons=b;show(t,{},[&bars](HWND w){bars+=state(w).range>0;PostMessageW(w,WM_CLOSE,0,0);});}check(!bars,"a question that fits has no scroll bar");}
 // The owner makes its fonts again while the window is open (display scale, high contrast).
 ui::init(host,96);check(show(c,look,[](HWND w){ui::init(host,144);ui::highContrast=true;SendMessageW(w,WM_SETTINGCHANGE,0,0);SetTimer(w,77,80,[](HWND h,UINT,UINT_PTR id,DWORD){KillTimer(h,id);check(stacked(h),"the layout follows new fonts");RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);PostMessageW(h,WM_CLOSE,0,0);});})==IDCANCEL,"fonts");
 // The owner is closed while the question is open: it ends as Cancel, without a crash.
 {const HWND other=CreateWindowW(L"ChoiceHost",L"Other",WS_OVERLAPPEDWINDOW|WS_VISIBLE,80,80,700,500,nullptr,nullptr,k.hInstance,nullptr);auto t=c;t.hwndParent=other;check(show(t,look,[other](HWND){DestroyWindow(other);})==IDCANCEL,"a closed owner cancels");}
 std::printf(failures?"%d failed\n":"choice window tests passed\n",failures);return failures?1:0;}
