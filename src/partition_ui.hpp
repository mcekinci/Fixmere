#pragma once
// Fixmere Disk > Partitions: the page. Disk picker, the disk as a picture, suggestions, actions, and the planned changes.
// The page only plans. Reading, asking how far a partition can shrink, and applying come in through Hooks, so tests use made-up disks.
#include "native_ui.hpp"
#include "ui_choice.hpp"
#include "disk_map_style.hpp"
#include "partition_engine.hpp"
#include <functional>
#include <memory>
#include <thread>

namespace partition_ui {
using namespace partition;
struct Hooks {
 std::function<std::vector<Drive>()> read=readDrives;
 std::function<std::uint64_t(const Drive&,std::uint64_t)> reclaimable;  /* bytes Windows can free by shrinking; runs on a worker */
 std::function<Outcome(const Drive&,const std::vector<Step>&,std::function<bool(std::size_t)>)> apply; /* runs on a worker; empty: planning only */
 std::function<bool(HWND,const std::wstring&,const std::wstring&,const std::wstring&,const wchar_t*)> confirm=[](HWND w,const std::wstring& title,const std::wstring& text,const std::wstring& more,const wchar_t* yes){return ui::ask(w,L"Fixmere Disk",title.c_str(),text.c_str(),more,{IDYES,yes},L"Cancel")==IDYES;};
 std::function<void(HWND,const std::wstring&,const std::wstring&,bool)> tell=[](HWND w,const std::wstring& title,const std::wstring& text,bool good){ui::notify(w,L"Fixmere Disk",title.c_str(),text.c_str(),good?TD_INFORMATION_ICON:TD_WARNING_ICON);};
 std::function<void(bool)> working; /* the window around the page: true while a plan is carried out */
 std::function<DWORD()> letters=GetLogicalDrives;
};
enum Id {Map=1001,Toggle,MapTitle,Refresh,SuggestTitle,SuggestSub,PartTitle,PartSub,FormTitle,SizeLabel,SizeEdit,SizeNote,FsLabel,FsBox,NameLabel,NameEdit,LetterLabel,LetterBox,FormWhy,FormAdd,FormBack,PlanTitle,PlanNote,Clear,Apply,DiskCard=1100,Row=1200,RowAdd=1300,Tile=1400,Chip=1500};
inline constexpr UINT ReadDone=WM_APP+60,ReclaimDone=WM_APP+61,StepNow=WM_APP+62,ApplyDone=WM_APP+63;inline constexpr UINT_PTR Wheel=1;

struct Paint {COLORREF light,dark;};
inline COLORREF hueOf(const Block& b){return disk_map::kindColor(b.kind==Kind::Efi?L"EFI":b.kind==Kind::Msr?L"MSR":b.kind==Kind::Recovery?L"Recovery":b.kind==Kind::Other?L"Other":L"Data");}
// Pixel widths for the picture: to scale, but no block narrower than least. The larger blocks pay for the small ones.
inline std::vector<int> widths(const std::vector<Block>& all,int total,int gap,int least){
 const std::size_t n=all.size();std::vector<int> out(n,0);if(!n)return out;
 const int count=static_cast<int>(n),room=(std::max)(count,total-gap*(count-1));least=(std::min)(least,room/count);std::vector<bool> fixed(n,false);
 for(bool again=true;again;){
  again=false;double bytes=0;int left=room;for(std::size_t i=0;i<n;++i)if(fixed[i])left-=least;else bytes+=static_cast<double>(all[i].length);
  for(std::size_t i=0;i<n;++i){out[i]=fixed[i]||bytes<=0?least:static_cast<int>(left*(static_cast<double>(all[i].length)/bytes));if(out[i]<least){fixed[i]=again=true;break;}}
 }
 int sum=0;std::size_t large=0;for(std::size_t i=0;i<n;++i){sum+=out[i];if(out[i]>out[large])large=i;}
 out[large]+=room-sum;return out;
}

class Page {
 struct Action {Do what=Do::Create;Style style=Style::Gpt;wchar_t glyph=0;std::wstring title,why;bool on=false,danger=false;};
 struct Reclaim {std::wstring key;std::uint64_t start=0,bytes=0;};
 struct Read {std::vector<Drive> drives;std::wstring error;};
 HWND root_=nullptr,view_=nullptr,map_=nullptr;Hooks hooks_;std::vector<Drive> drives_;std::map<std::wstring,std::vector<Step>> plans_;std::vector<Step> none_;
 int disk_=-1,scroll_=0,target_=0,range_=0;std::uint64_t at_=0;bool before_=false,form_=false,reading_=false,again_=false,laying_=false;Do doing_=Do::Create;std::wstring notice_;
 std::vector<HWND> cards_,rows_,adds_,tiles_,chips_;std::vector<Advice> advice_;std::vector<Action> actions_;std::thread reader_,asker_,writer_;std::atomic<bool> stop_{false};bool working_=false,closing_=false;std::wstring review_;std::size_t step_=0;Outcome outcome_;std::shared_ptr<Read> fresh_;
 static Page* of(HWND w){return reinterpret_cast<Page*>(GetWindowLongPtrW(w,GWLP_USERDATA));}
 static std::size_t z(int i){return static_cast<std::size_t>(i);}
 static int dip(int px){return MulDiv(px,96,static_cast<int>(ui::dpi));}

 // ---- state
 static std::wstring key(const Drive& d){return std::to_wstring(d.number)+L"|"+d.identity;}
 const Drive* drive()const{return disk_>=0&&z(disk_)<drives_.size()?&drives_[z(disk_)]:nullptr;}
 std::vector<Step>& steps(){const auto* d=drive();none_.clear();return d?plans_[key(*d)]:none_;}
 Model planned(){const auto* d=drive();return d?replay(d->now,steps()).result:Model{};}
 Model shown(){const auto* d=drive();return d&&before_?d->now:planned();}
 Block chosen(){for(const auto& b:blocks(planned()))if(b.start==at_)return b;return {};}
 std::size_t rowCount()const{return (std::max)(std::size_t(1),advice_.size());}
 // Letters in use now or in a plan, on every disk. A letter that a plan gives up is free again.
 DWORD usedLetters(){
  DWORD used=hooks_.letters()|3u;const auto bit=[](wchar_t c){return c>=L'A'&&c<=L'Z'?1u<<(c-L'A'):0u;};
  for(const auto& d:drives_)for(const auto& p:d.now.parts)used&=~bit(p.letter);
  for(const auto& d:drives_)for(const auto& p:replay(d.now,plans_[key(d)]).result.parts)used|=bit(p.letter);
  return used;
 }
 wchar_t freeLetter(){const auto used=usedLetters();for(wchar_t c=L'D';c<=L'Z';++c)if(!(used&(1u<<(c-L'A'))))return c;return 0;}
 // Keeps the choice, or takes the largest data partition, or free space when there is none: what a technician usually came for.
 void chooseBlock(){const auto all=blocks(planned());const Block* best=nullptr;for(const auto& b:all){if(b.start==at_)return;if((b.kind==Kind::Data||b.kind==Kind::Free)&&(!best||(b.kind==Kind::Data&&best->kind==Kind::Free)||(b.kind==best->kind&&b.length>best->length)))best=&b;}at_=best?best->start:0;}

 // ---- drawing
 static void fill(HDC dc,const RECT& r,COLORREF c){const HBRUSH b=CreateSolidBrush(c);FillRect(dc,&r,b);DeleteObject(b);}
 static void line(HDC dc,const std::wstring& s,RECT r,HFONT f,COLORREF c,UINT how=DT_LEFT|DT_VCENTER){SetBkMode(dc,TRANSPARENT);SetTextColor(dc,c);const auto old=SelectObject(dc,f);DrawTextW(dc,s.c_str(),-1,&r,how|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);SelectObject(dc,old);}
 static void focusRing(DRAWITEMSTRUCT* p,int inset=3){if((p->itemState&ODS_FOCUS)&&!(p->itemState&ODS_NOFOCUSRECT)){RECT r=p->rcItem;InflateRect(&r,-ui::d(inset),-ui::d(inset));SetTextColor(p->hDC,ui::ink);DrawFocusRect(p->hDC,&r);}}
 static bool hot(HWND w){return GetPropW(w,L"FixmereHover")!=nullptr;}
 static std::wstring diskLine(const Drive& d){return sizeText(d.now.bytes)+L" "+d.bus+L", "+(d.now.style==Style::Gpt?L"GPT":d.now.style==Style::Mbr?L"MBR":L"not set up");}
 void drawDisk(DRAWITEMSTRUCT* p,int i){
  const auto& d=drives_[z(i)];const bool on=i==disk_;HDC dc=p->hDC;const RECT r=p->rcItem;fill(dc,r,ui::surfaceBack(p->hwndItem));
  ui::roundRect(dc,r,ui::d(8),hot(p->hwndItem)||on?ui::tintAccent():ui::white,on?ui::tokenColor(ui::accent,COLOR_HIGHLIGHT):ui::hairline(),on?float(ui::d(2)):1.f);
  const RECT icon{r.left+ui::d(12),r.top+ui::d(14),r.left+ui::d(48),r.top+ui::d(50)};const bool usb=d.bus==L"USB"||d.bus==L"SD"||d.bus==L"MMC";
  const Paint tint=d.now.running?Paint{RGB(226,239,251),RGB(20,83,135)}:usb?Paint{RGB(253,240,213),RGB(138,90,0)}:Paint{RGB(220,243,240),RGB(12,86,81)};
  ui::roundRect(dc,icon,ui::d(8),ui::tokenColor(tint.light,COLOR_WINDOW),ui::highContrast?ui::ink:CLR_NONE);ui::glyph(dc,icon,d.now.running?wchar_t(0xE7F8):usb?wchar_t(0xE88E):wchar_t(0xEDA2),ui::tokenColor(tint.dark,COLOR_WINDOWTEXT),20);
  RECT t{icon.right+ui::d(12),r.top+ui::d(10),r.right-ui::d(10),r.top+ui::d(32)};const auto title=L"Disk "+std::to_wstring(d.number);line(dc,title,t,ui::strong,ui::ink);
  RECT side=t;side.left+=ui::textPx(p->hwndItem,ui::strong,title.c_str())+ui::d(8);const auto plan=plans_.find(key(d));
  if(!on&&plan!=plans_.end()&&!plan->second.empty())ui::chip(dc,side,L"Planned",2,true,true);else if(d.now.running)ui::chip(dc,side,L"This Windows",0,true,true);
  t.top=t.bottom;t.bottom+=ui::d(18);line(dc,d.model,t,ui::captionFont,ui::muted);t.top=t.bottom;t.bottom+=ui::d(18);line(dc,diskLine(d),t,ui::captionFont,ui::muted);focusRing(p);
 }
 std::pair<std::wstring,std::wstring> rowText(int i)const{
  if(!advice_.empty())return {advice_[z(i)].title,advice_[z(i)].detail};
  const auto* d=drive();if(!d)return {reading_?L"Reading the disks...":L"No disk found",reading_?L"Nothing is written.":L"Connect a disk and press Refresh."};
  if(!d->now.blocked.empty())return {L"This disk is off limits",d->now.blocked};
  if(d->now.offline)return {L"This disk is offline",L"Bring it online in Windows first."};
  if(d->now.readOnly)return {L"This disk is write protected",L"Nothing on it can be changed."};
  return {L"Nothing to fix on this disk",L"Fixmere checked the free space, the alignment and Recovery."};
 }
 int rowLevel(int i)const{if(!advice_.empty())return advice_[z(i)].level==2?2:0;const auto* d=drive();return !d?0:d->now.blocked.empty()&&!d->now.offline&&!d->now.readOnly?1:2;}
 void drawRow(DRAWITEMSTRUCT* p,int i){
  HDC dc=p->hDC;const RECT r=p->rcItem;fill(dc,r,ui::white);if(i){RECT rule=r;rule.bottom=rule.top+1;fill(dc,rule,ui::hairline());}
  const int level=rowLevel(i);COLORREF tint,strongColor;ui::tone(level,tint,strongColor);const bool fix=z(i)<advice_.size()&&!advice_[z(i)].fix.empty();
  const RECT icon{r.left,r.top+ui::d(12),r.left+ui::d(34),r.top+ui::d(46)};ui::roundRect(dc,icon,ui::d(8),tint,ui::highContrast?ui::ink:CLR_NONE);ui::glyph(dc,icon,fix?wchar_t(0xE740):ui::toneGlyph(level),strongColor,18);
  RECT t{icon.right+ui::d(12),r.top+ui::d(10),r.right-(fix?ui::d(76):0),r.bottom};const auto say=rowText(i);SetBkMode(dc,TRANSPARENT);t.top+=ui::choice::block(dc,ui::strong,ui::ink,say.first,t,true);ui::choice::block(dc,ui::captionFont,ui::muted,say.second,t,true);
 }
 void drawTile(DRAWITEMSTRUCT* p,const Action& a){
  HDC dc=p->hDC;const RECT r=p->rcItem;fill(dc,r,ui::surfaceBack(p->hwndItem));const bool pressed=(p->itemState&ODS_SELECTED)!=0,live=a.on&&hot(p->hwndItem);
  ui::roundRect(dc,r,ui::d(8),!a.on?ui::tintSoft():pressed?ui::tokenColor(RGB(214,230,245),COLOR_WINDOW):live?ui::tintAccent():ui::white,live?ui::tokenColor(ui::accent,COLOR_HIGHLIGHT):a.on?ui::controlEdge():ui::hairline());
  const COLORREF main=!a.on?ui::tokenColor(ui::muted,COLOR_GRAYTEXT):a.danger?ui::tokenColor(RGB(176,38,38),COLOR_WINDOWTEXT):ui::tokenColor(ui::accent,COLOR_WINDOWTEXT);
  const RECT icon{r.left+ui::d(12),r.top+ui::d(10),r.left+ui::d(34),r.top+ui::d(32)};ui::glyph(dc,icon,a.glyph,main,18);line(dc,a.title,RECT{icon.right+ui::d(8),icon.top,r.right-ui::d(8),icon.bottom},ui::strong,a.on?ui::ink:main);
  SetBkMode(dc,TRANSPARENT);ui::choice::block(dc,ui::captionFont,ui::tokenColor(ui::muted,a.on?COLOR_WINDOWTEXT:COLOR_GRAYTEXT),a.why,RECT{r.left+ui::d(12),r.top+ui::d(36),r.right-ui::d(12),r.bottom},true);focusRing(p);
 }
 std::wstring chipText(int i){const auto* d=drive();const auto& s=steps();if(!d||z(i)>=s.size())return {};const std::vector<Step> first(s.begin(),s.begin()+i);return describe(replay(d->now,first).result,s[z(i)]);}
 void drawChip(DRAWITEMSTRUCT* p,int i){
  HDC dc=p->hDC;const RECT r=p->rcItem;const COLORREF dark=ui::tokenColor(RGB(74,51,133),COLOR_WINDOWTEXT);fill(dc,r,ui::surfaceBack(p->hwndItem));
  ui::roundRect(dc,r,(r.bottom-r.top)/2,ui::tokenColor(hot(p->hwndItem)||(working_&&z(i)==step_)?RGB(224,214,247):RGB(238,232,251),COLOR_WINDOW),ui::highContrast?ui::ink:CLR_NONE);
  const RECT dot{r.left+ui::d(5),r.top+ui::d(5),r.left+ui::d(27),r.top+ui::d(27)};ui::roundRect(dc,dot,ui::d(11),ui::tokenColor(RGB(98,72,164),COLOR_HIGHLIGHT),CLR_NONE);const COLORREF light=ui::tokenColor(RGB(255,255,255),COLOR_HIGHLIGHTTEXT);if(working_&&z(i)<step_)ui::glyph(dc,dot,0xE73E,light,12);else line(dc,std::to_wstring(i+1),dot,ui::captionFont,light,DT_CENTER|DT_VCENTER);
  line(dc,chipText(i),RECT{dot.right+ui::d(7),r.top,r.right-ui::d(26),r.bottom},ui::body,dark);if(!working_||z(i)==step_)ui::glyph(dc,RECT{r.right-ui::d(26),r.top,r.right-ui::d(6),r.bottom},working_?wchar_t(0xE916):wchar_t(0xE711),dark,working_?14:11);focusRing(p,2);
 }
 static std::vector<RECT> mapBoxes(const std::vector<Block>& all,const RECT& c){std::vector<RECT> out;int x=ui::d(3);for(const int one:widths(all,c.right-ui::d(6),ui::d(5),ui::d(74))){out.push_back({x,ui::d(3),x+one,c.bottom-ui::d(3)});x+=one+ui::d(5);}return out;}
 void drawMap(HDC dc,const RECT& c){
  fill(dc,c,ui::white);const auto all=blocks(shown());const auto* d=drive();const COLORREF chosenEdge=ui::tokenColor(ui::accent,COLOR_HIGHLIGHT);
  const bool keys=GetFocus()==map_&&!(SendMessageW(map_,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS); /* the heavier edge is for keyboard use; a click keeps it thin */
  if(all.empty()){disk_map::space(dc,RECT{ui::d(3),ui::d(3),c.right-ui::d(3),c.bottom-ui::d(3)},ui::tintSoft(),keys?chosenEdge:CLR_NONE,keys?ui::d(2):1);line(dc,!d?(reading_?L"Reading the disks...":L"No disk"):d->now.blocked.empty()?L"This disk is empty and not set up yet":L"Not readable",c,ui::body,ui::muted,DT_CENTER|DT_VCENTER);return;}
  const auto boxes=mapBoxes(all,c);
  for(std::size_t i=0;i<all.size();++i){
   const auto& b=all[i];const RECT r=boxes[i];const bool open=b.kind==Kind::Free;const auto hue=hueOf(b);
   const bool on=b.start==at_;const int width=on?ui::d(keys||ui::highContrast?2:1):1;const COLORREF edge=on?chosenEdge:CLR_NONE;RECT inner=r;InflateRect(&inner,1-width,1-width);
   if(open)disk_map::space(dc,r,ui::tintSoft(),edge,width);else disk_map::part(dc,r,hue,edge,width);
   if(b.used&&b.length)disk_map::used(dc,inner,hue,static_cast<double>(b.used)/static_cast<double>(b.length));
   const int middle=(r.top+r.bottom)/2,in=ui::d(8);line(dc,open?L"Free":name(b),RECT{r.left+in,middle-ui::d(18),r.right-ui::d(4),middle},ui::strong,ui::ink);
   auto detail=sizeText(b.length);const auto longer=(b.fs.empty()?L"":b.fs+L"  \u00B7  ")+(b.used?sizeText(b.used)+L" of "+detail+L" used":detail);if(ui::textPx(map_,ui::captionFont,longer.c_str())<=r.right-r.left-in-ui::d(4))detail=longer;
   line(dc,detail,RECT{r.left+in,middle,r.right-ui::d(4),middle+ui::d(18)},ui::captionFont,ui::muted);
  }
 }

 // ---- what can be done with the chosen block
 static Step sample(const Block& b,Do what,Style style=Style::Gpt){Step s;s.what=what;s.start=b.start;s.style=style;s.fs=L"NTFS";s.bytes=MiB;return s;}
 void collect(){
  actions_.clear();advice_.clear();if(!drive())return;const auto m=planned();advice_=suggest(drive()->now);const auto b=chosen(); /* suggestions are about the disk as it is; a fix that no longer fits the plan goes away */
  advice_.erase(std::remove_if(advice_.begin(),advice_.end(),[&](const Advice& a){return !a.fix.empty()&&(!replay(m,a.fix).ok()||(!steps().empty()&&a.fix[0].what==Do::Extend&&touched(a.fix[0].start)));}),advice_.end());const auto fs=badFormat(L"NTFS",b.length,m.logical).empty()?L"NTFS":L"FAT32";
  const auto add=[&](const Step& s,wchar_t glyph,const wchar_t* title,std::wstring about,bool danger=false){const auto why=refuse(m,s);actions_.push_back({s.what,s.style,glyph,title,why.empty()?std::move(about):why,why.empty(),danger});};
  if(m.style==Style::Raw){add(sample(b,Do::Initialise),0xE73E,L"Set up as GPT",L"For most disks and all new PCs");add(sample(b,Do::Initialise,Style::Mbr),0xE81C,L"Set up as MBR",L"For old PCs, up to 2 TB");return;}
  if(b.length&&b.kind==Kind::Free){auto s=sample(b,Do::Create);s.bytes=b.length;if(s.fs!=fs||b.length<16*MiB)s.fs=fs;add(s,0xE710,L"New partition",L"Up to "+sizeText(b.length));}
  else if(b.length){
   add(sample(b,Do::Extend),0xE740,L"Grow",L"Up to "+sizeText(down(freeAfter(m,b)))+L" more");add(sample(b,Do::Shrink),0xE73F,L"Shrink",L"Makes free space after it");
   const auto names=refuse(m,sample(b,Do::Label));if(names.empty()||refuse(m,sample(b,Do::Letter)).empty())actions_.push_back({Do::Label,Style::Gpt,0xE8AC,L"Letter, name",b.letter?std::wstring(L"Now ")+b.letter+L":":L"No letter now",true,false});else actions_.push_back({Do::Label,Style::Gpt,0xE8AC,L"Letter, name",names,false,false});
   auto s=sample(b,Do::Format);s.fs=fs;add(s,0xE75C,L"Format",L"Erases its files",true);add(sample(b,Do::Delete),0xE74D,L"Delete",L"Erases its files",true);
  }
  add(sample(b,Do::Clean),0xE894,L"Clean the disk",L"Removes every partition",true);
 }
 bool touched(std::uint64_t start){return std::any_of(steps().begin(),steps().end(),[&](const Step& s){return s.start==start;});}
 void plan(std::vector<Step> more){auto& s=steps();s.insert(s.end(),more.begin(),more.end());before_=form_=false;notice_.clear();chooseBlock();update();}

 // ---- the form for one action
 HWND item(int id)const{return GetDlgItem(view_,id);}
 static std::wstring textOf(HWND w){std::wstring s(z(GetWindowTextLengthW(w))+1,0);s.resize(z(GetWindowTextW(w,s.data(),static_cast<int>(s.size()))));return s;}
 static std::wstring pick(HWND box){return ui::comboItem(box,static_cast<int>(SendMessageW(box,CB_GETCURSEL,0,0)));}
 static std::wstring exact(std::uint64_t bytes){return bytes%GiB?std::to_wstring(bytes/MiB)+L" MB":std::to_wstring(bytes/GiB)+L" GB";}
 bool sized()const{return doing_==Do::Create||doing_==Do::Extend||doing_==Do::Shrink;}
 std::uint64_t most(){const auto b=chosen();if(doing_==Do::Create)return b.length;if(doing_==Do::Extend)return down(freeAfter(planned(),b));const auto files=b.used+16*MiB;return b.length>files?(std::min)(down(b.length-files),down(b.reclaimable)):0;}
 void openForm(Do what){
  doing_=what;form_=true;const auto b=chosen();const auto m=planned();
  SetWindowTextW(item(FormTitle),(what==Do::Create?std::wstring(L"New partition"):(what==Do::Extend?L"Grow ":what==Do::Shrink?L"Shrink ":what==Do::Format?L"Format ":L"Letter and name of ")+name(b)).c_str());
  SetWindowTextW(item(SizeLabel),what==Do::Create?L"Size":what==Do::Extend?L"Add":L"Free up");SetWindowTextW(item(SizeEdit),what==Do::Shrink?L"":exact(most()).c_str());
  const HWND fs=item(FsBox);SendMessageW(fs,CB_RESETCONTENT,0,0);for(const auto* f:{L"NTFS",L"exFAT",L"FAT32"})if(badFormat(f,b.length,m.logical).empty()||(what==Do::Create&&!wcscmp(f,L"FAT32")))SendMessageW(fs,CB_ADDSTRING,0,LPARAM(f)); /* a smaller new partition can be FAT32 */
  SendMessageW(fs,CB_SETCURSEL,0,0);SetWindowTextW(item(NameEdit),what==Do::Create?L"Data":b.label.c_str());
  const HWND box=item(LetterBox);SendMessageW(box,CB_RESETCONTENT,0,0);SendMessageW(box,CB_ADDSTRING,0,LPARAM(L"No letter"));const auto used=usedLetters();const wchar_t want=what==Do::Create?freeLetter():b.letter;WPARAM at=0;
  for(wchar_t c=L'C';c<=L'Z';++c)if(c==want||!(used&(1u<<(c-L'A')))){const wchar_t t[]={c,L':',0};const auto i=SendMessageW(box,CB_ADDSTRING,0,LPARAM(t));if(c==want)at=WPARAM(i);}
  SendMessageW(box,CB_SETCURSEL,at,0);if(what==Do::Shrink)askReclaimable();
  update();check();reveal(item(FormAdd));SetFocus(item(sized()?SizeEdit:what==Do::Format?FsBox:NameEdit));for(const int id:{SizeEdit,NameEdit})SendMessageW(item(id),EM_SETSEL,0,-1);
 }
 std::vector<Step> formSteps(){
  const auto b=chosen();Step s=sample(b,doing_);s.bytes=parseSize(textOf(item(SizeEdit)));s.fs=pick(item(FsBox));s.label=textOf(item(NameEdit));const auto letter=pick(item(LetterBox));s.letter=letter.size()==2?letter[0]:wchar_t(0);
  if(doing_!=Do::Label)return {s};
  std::vector<Step> out;if(s.label!=b.label)out.push_back(s);if(s.letter!=b.letter){s.what=Do::Letter;out.push_back(s);}
  return out;
 }
 void check(){
  if(!form_)return;const auto s=formSteps();std::wstring why;const auto typed=textOf(item(SizeEdit));
  if(sized()&&!s[0].bytes)why=typed.empty()?L"Type a size, for example 500 MB or 100 GB.":L"That is not a size. Try 500 MB or 100 GB.";
  else if(s.empty())why=L"Nothing is different yet.";
  else why=replay(planned(),s).why;
  SetWindowTextW(item(SizeNote),(asker_.joinable()&&doing_==Do::Shrink?L"Asking Windows...":L"Up to "+exact(most())).c_str());SetWindowTextW(item(FormWhy),why.c_str());EnableWindow(item(FormAdd),why.empty());
 }
 void askReclaimable(){
  const auto* d=drive();const auto b=chosen();if(!d||!hooks_.reclaimable||asker_.joinable()||b.reclaimable!=UINT64_MAX)return;
  const auto* real=partAt(d->now,b.start);if(!real||real->length!=b.length)return; /* only the disk as it is now can be asked */
  asker_=std::thread([ask=hooks_.reclaimable,copy=*d,start=b.start,root=root_]{auto out=std::make_unique<Reclaim>(Reclaim{key(copy),start,ask(copy,start)});if(PostMessageW(root,ReclaimDone,0,LPARAM(out.get())))out.release();});
 }

 // ---- layout, in DIPs
 static bool visible(HWND w){return (GetWindowLongPtrW(w,GWL_STYLE)&WS_VISIBLE)!=0;}
 static void show(HWND w,bool on){if(visible(w)!=on)ShowWindow(w,on?SW_SHOWNA:SW_HIDE);}
 bool pool(std::vector<HWND>& all,std::size_t n,int first,HWND parent,bool button){
  const bool more=all.size()<n;while(all.size()<n){const int id=first+static_cast<int>(all.size());all.push_back(button?ui::button(parent,L"",id):ui::text(parent,L"",id,nullptr,SS_OWNERDRAW));}
  for(std::size_t i=0;i<all.size();++i)show(all[i],i<n);
  return more;
 }
 // Tab follows the page from top to bottom, whatever was made first.
 void tabOrder(){
  std::vector<HWND> in=cards_;for(const int id:{Toggle,Refresh})in.push_back(item(id));in.push_back(map_);in.insert(in.end(),adds_.begin(),adds_.end());in.insert(in.end(),tiles_.begin(),tiles_.end());for(const int id:{SizeEdit,FsBox,NameEdit,LetterBox,FormAdd,FormBack})in.push_back(item(id));
  for(auto i=in.rbegin();i!=in.rend();++i)SetWindowPos(*i,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
  for(const HWND w:{GetDlgItem(root_,Apply),GetDlgItem(root_,Clear)})SetWindowPos(w,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
  SetWindowPos(GetDlgItem(root_,Apply),HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOREDRAW);
 }
 void names(){
  for(std::size_t i=0;i<drives_.size();++i){const auto& d=drives_[i];ui::named(cards_[i],(L"Disk "+std::to_wstring(d.number)+L", "+d.model+L", "+diskLine(d)+(d.now.running?L", runs this Windows":L"")+(static_cast<int>(i)==disk_?L", selected":L"")).c_str());}
  if(!form_)for(std::size_t i=0;i<actions_.size();++i)ui::named(tiles_[i],(actions_[i].title+(actions_[i].on?L". ":L", not possible. ")+actions_[i].why).c_str());
  for(std::size_t i=0;i<steps().size();++i)ui::named(chips_[i],(L"Remove from the plan: "+chipText(static_cast<int>(i))).c_str());
  for(std::size_t i=0;i<rowCount();++i){const auto t=rowText(static_cast<int>(i));SetWindowTextW(rows_[i],(t.first+L". "+t.second).c_str());if(i<advice_.size())ui::named(adds_[i],(L"Add to the plan: "+t.first).c_str());}
  const auto b=chosen();ui::named(map_,(b.length?(b.kind==Kind::Free?std::wstring(L"Free space"):name(b))+L", "+sizeText(b.length)+(b.used?L", "+sizeText(b.used)+L" used":L"")+L". Left and right arrows choose another part.":std::wstring(L"Disk map, empty")).c_str());
 }
 void update(){
  const auto* d=drive();collect();const bool changed=!steps().empty();if(!changed)before_=false;const auto b=chosen();
  bool more=pool(cards_,drives_.size(),DiskCard,view_,true);if(pool(rows_,rowCount(),Row,view_,false)){for(const HWND w:rows_)SetWindowLongPtrW(w,GWL_STYLE,GetWindowLongPtrW(w,GWL_STYLE)|WS_CLIPSIBLINGS);more=true;} /* the Add button stands on its row */ more=pool(adds_,advice_.size(),RowAdd,view_,true)||more;more=pool(tiles_,form_?0:actions_.size(),Tile,view_,true)||more;pool(chips_,steps().size(),Chip,root_,true);if(more)tabOrder();
  for(std::size_t i=0;i<advice_.size();++i){SetWindowTextW(adds_[i],L"Add");show(adds_[i],!advice_[i].fix.empty());}
  SetWindowTextW(item(MapTitle),!d?L"Disk":(L"Disk "+std::to_wstring(d->number)+(changed&&!before_?L" after your changes":L" now")).c_str());SetWindowTextW(item(Toggle),before_?L"Show after":L"Show now");show(item(Toggle),changed);
  SetWindowTextW(item(PartTitle),!d?L"":!b.length?L"Empty disk":((b.kind==Kind::Free?std::wstring(L"Free space"):name(b))+L", "+sizeText(b.length)).c_str());
  std::wstring sub;if(b.length&&b.kind!=Kind::Free)sub=(b.locked?L"BitLocker, locked":b.fs.empty()?L"No file system that Windows can read":b.fs)+std::wstring(b.windows?L", Windows runs from it":b.startsPc?L", this PC starts from it":b.pageFile?L", holds the page file":b.holdsWindows?L", holds a Windows that is not running":L"");
  SetWindowTextW(item(PartSub),sub.c_str());show(GetDlgItem(root_,Clear),changed&&!working_);show(GetDlgItem(root_,Apply),changed);SetWindowTextW(GetDlgItem(root_,Apply),working_?L"Stop after this step":review_.empty()?L"Review and apply":L"Reading the disk...");EnableWindow(GetDlgItem(root_,Apply),hooks_.apply!=nullptr&&!stop_);
  EnableWindow(view_,!working_);for(const HWND w:chips_)EnableWindow(w,!working_);
  relayout();names();RedrawWindow(root_,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
 }
 // The bar with the planned steps. A low window shows only the newest ones; the older ones are a count. Returns its height.
 int bar(int width,int height,bool put,int top){
  const HWND apply=GetDlgItem(root_,Apply),clear=GetDlgItem(root_,Clear),note=GetDlgItem(root_,PlanNote);const std::size_t n=steps().size();const int applyW=ui::fitButton(apply),clearW=ui::fitButton(clear),x0=100,limit=n?width-applyW-clearW-48:width-24,rowsMost=height<560?1:2;
  std::vector<int> wide(n);for(std::size_t i=0;i<n;++i)wide[i]=(std::max)(60,(std::min)(limit-x0,dip(ui::textPx(chips_[i],ui::body,chipText(static_cast<int>(i)).c_str()))+68));
  int x=x0,row=0;std::size_t hidden=0;const auto next=[&](std::size_t i){if(x>x0&&x+wide[i]>limit){++row;x=x0;}const int at=x;x+=wide[i]+8;return at;};
  for(;hidden<n;++hidden){x=x0;row=0;for(std::size_t i=hidden;i<n;++i)next(i);if(row<rowsMost)break;}
  x=x0;row=0;for(std::size_t i=0;i<n;++i){const bool on=i>=hidden;const int at=on?next(i):0;if(put){show(chips_[i],on);if(on)ui::place(chips_[i],at,top+14+row*40,wide[i],32);}}
  const int h=60+row*40+(hidden?20:0);if(!put)return h;
  const auto say=hidden?std::to_wstring(hidden)+L" earlier, listed in the review":!notice_.empty()?notice_:std::wstring(L"Nothing yet. Nothing is written until you apply.");SetWindowTextW(note,say.c_str());show(note,!n||hidden);
  ui::place(GetDlgItem(root_,PlanTitle),24,top+18,72,24);ui::place(note,x0,hidden?top+h-26:top+20,limit-x0,20);ui::place(apply,width-24-applyW,top+12,applyW,36);ui::place(clear,width-32-applyW-clearW,top+12,clearW,36);return h;
 }
 int measure(HFONT f,const std::wstring& s,int width)const{HDC dc=GetDC(view_);const int h=ui::choice::block(dc,f,ui::ink,s,RECT{0,0,ui::d((std::max)(40,width)),0},false);ReleaseDC(view_,dc);return dip(h)+1;}
 void put(int id,int x,int y,int w,int h){ui::place(item(id),x,y,w,h);}
 int placeAdvice(int x,int top,int w){
  put(SuggestTitle,x+20,top+14,w-40,24);put(SuggestSub,x+20,top+38,w-40,20);int y=top+64;
  for(std::size_t i=0;i<rowCount();++i){const bool fix=i<advice_.size()&&!advice_[i].fix.empty();const int room=w-40-(fix?76:0);const auto t=rowText(static_cast<int>(i));const int h=(std::max)(58,20+measure(ui::strong,t.first,room-46)+measure(ui::captionFont,t.second,room-46));ui::place(rows_[i],x+20,y,w-40,h);if(fix)ui::place(adds_[i],x+w-84,y+(h-34)/2,64,34);y+=h;}
  return y-top+10;
 }
 int placePart(int x,int top,int w){
  const int left=x+20,inner=w-40;const bool fs=doing_==Do::Create||doing_==Do::Format,label=fs||doing_==Do::Label,letter=doing_==Do::Create||doing_==Do::Label;
  for(const int id:{PartTitle,PartSub})show(item(id),!form_);
  for(const auto& [id,on]:{std::pair<int,bool>{FormTitle,true},{FormWhy,true},{FormAdd,true},{FormBack,true},{SizeLabel,sized()},{SizeEdit,sized()},{SizeNote,sized()},{FsLabel,fs},{FsBox,fs},{NameLabel,label},{NameEdit,label},{LetterLabel,letter},{LetterBox,letter}})show(item(id),form_&&on);
  if(!form_){
   put(PartTitle,left,top+14,inner,24);put(PartSub,left,top+38,inner,20);const int columns=inner>=420?3:2,tile=(inner-(columns-1)*8)/columns;int y=top+66;
   for(std::size_t i=0;i<actions_.size();i+=z(columns)){const std::size_t end=(std::min)(actions_.size(),i+z(columns));int h=76;for(std::size_t k=i;k<end;++k)h=(std::max)(h,46+measure(ui::captionFont,actions_[k].why,tile-24));for(std::size_t k=i;k<end;++k)ui::place(tiles_[k],left+static_cast<int>(k-i)*(tile+8),y,tile,h);y+=h+8;}
   return y-top+12;
  }
  put(FormTitle,left,top+14,inner,24);int y=top+50;const auto field=[&](int name,int id,int wide,int h=34){put(name,left,y+7,84,20);put(id,left+88,y,(std::min)(wide,inner-88),h);};
  if(sized()){field(SizeLabel,SizeEdit,120);put(SizeNote,left+218,y+7,(std::max)(1,inner-218),20);y+=42;}
  if(fs){field(FsLabel,FsBox,170,300);y+=42;}
  if(label){field(NameLabel,NameEdit,260);y+=42;}
  if(letter){field(LetterLabel,LetterBox,130,300);y+=42;}
  put(FormWhy,left,y,inner,38);y+=42;const int add=ui::fitButton(item(FormAdd)),back=ui::fitButton(item(FormBack));put(FormAdd,left,y,add,36);put(FormBack,left+add+8,y,back,36);return y+36-top+16;
 }
 int arrange(int width){
  const int x=8,span=(std::max)(320,width-32),n=static_cast<int>(drives_.size());int y=16-scroll_;ui::clearCards(view_);
  if(n){const int columns=std::clamp(span/230,1,(std::min)(n,4)),w=(span-(columns-1)*12)/columns;for(int i=0;i<n;++i)ui::place(cards_[z(i)],x+i%columns*(w+12),y+i/columns*88,w,78);y+=(n+columns-1)/columns*88+2;}
  ui::card(view_,x,y,span,154);const int refresh=ui::fitButton(item(Refresh)),toggle=ui::fitButton(item(Toggle)),right=x+span-20;put(MapTitle,x+20,y+16,span-56-refresh-toggle,26);put(Refresh,right-refresh,y+12,refresh,34);put(Toggle,right-refresh-8-toggle,y+12,toggle,34);
  ui::place(map_,x+17,y+56,span-34,78);y+=166;
  if(span>=660){const int left=(span-12)/2,h=(std::max)(placeAdvice(x,y,left),placePart(x+left+12,y,span-12-left));ui::card(view_,x,y,left,h);ui::card(view_,x+left+12,y,span-12-left,h);y+=h;}
  else{int h=placePart(x,y,span);ui::card(view_,x,y,span,h);y+=h+12;h=placeAdvice(x,y,span);ui::card(view_,x,y,span,h);y+=h;}
  return y+scroll_+16;
 }
 void relayout(){
  if(laying_||!view_)return;
  laying_=true;RECT c{};GetClientRect(root_,&c);const int w=dip(c.right),h=dip(c.bottom),foot=bar(w,h,false,0);ui::actionBar(root_,h-foot);
  SetWindowPos(view_,nullptr,0,0,c.right,(std::max)(1,static_cast<int>(c.bottom)-ui::d(foot)),SWP_NOZORDER|SWP_NOACTIVATE);bar(w,h,true,h-foot);
  for(int pass=0;pass<3;++pass){
   RECT v{},after{};GetClientRect(view_,&v);const int need=arrange(dip(v.right)),page=(std::max)(1,dip(v.bottom));range_=(std::max)(0,need-page);if(scroll_>range_){scroll_=target_=range_;continue;}
   SCROLLINFO s{sizeof(s),SIF_RANGE|SIF_PAGE|SIF_POS};s.nMax=need-1;s.nPage=static_cast<UINT>(page);s.nPos=scroll_;SetScrollInfo(view_,SB_VERT,&s,TRUE);GetClientRect(view_,&after);if(after.right==v.right)break; /* a scroll bar that came or went changes the width */
  }
  laying_=false;RedrawWindow(root_,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
 }
 void scrollTo(int to){to=std::clamp(to,0,range_);if(to==scroll_)return;const int from=scroll_;scroll_=to;SCROLLINFO s{sizeof(s),SIF_POS};s.nPos=to;SetScrollInfo(view_,SB_VERT,&s,TRUE);ui::scrollPage(view_,from,to);}
 void reveal(HWND w){if(!IsChild(view_,w))return;RECT r=ui::inParent(w),c{};GetClientRect(view_,&c);int to=scroll_;if(r.bottom+ui::d(12)>c.bottom)to+=dip(r.bottom+ui::d(12)-c.bottom);if(r.top<ui::d(8))to=scroll_+dip(r.top-ui::d(12));target_=std::clamp(to,0,range_);scrollTo(target_);}

 // ---- messages
 void choose(std::uint64_t start){before_=false;if(start!=at_)form_=false;at_=start;update();NotifyWinEvent(EVENT_OBJECT_NAMECHANGE,map_,OBJID_CLIENT,CHILDID_SELF);}
 LRESULT mapMessage(HWND w,UINT m,WPARAM a,LPARAM b){
  switch(m){
  case WM_ERASEBKGND:return 1;
  case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);RECT c{};GetClientRect(w,&c);HDC mem=CreateCompatibleDC(dc);const HBITMAP bmp=CreateCompatibleBitmap(dc,(std::max)(1L,c.right),(std::max)(1L,c.bottom));const auto old=SelectObject(mem,bmp);drawMap(mem,c);BitBlt(dc,0,0,c.right,c.bottom,mem,0,0,SRCCOPY);SelectObject(mem,old);DeleteObject(bmp);DeleteDC(mem);EndPaint(w,&ps);return 0;}
  case WM_GETDLGCODE:return DLGC_WANTARROWS;
  case WM_SETFOCUS:reveal(w);[[fallthrough]];
  case WM_KILLFOCUS:InvalidateRect(w,nullptr,FALSE);return 0;
  case WM_LBUTTONDOWN:{SetFocus(w);RECT c{};GetClientRect(w,&c);const auto all=blocks(shown());const auto boxes=mapBoxes(all,c);const POINT p{static_cast<short>(LOWORD(b)),static_cast<short>(HIWORD(b))};for(std::size_t i=0;i<all.size();++i)if(PtInRect(&boxes[i],p)){choose(all[i].start);break;}return 0;}
  case WM_KEYDOWN:{const auto all=blocks(planned());if(all.empty())return 0;int i=0;const int last=static_cast<int>(all.size())-1;for(int k=0;k<=last;++k)if(all[z(k)].start==at_)i=k;const int to=a==VK_LEFT||a==VK_UP?i-1:a==VK_RIGHT||a==VK_DOWN?i+1:a==VK_HOME?0:a==VK_END?last:i;if(to!=i)choose(all[z(std::clamp(to,0,last))].start);return 0;}
  }
  return DefWindowProcW(w,m,a,b);
 }
 static int within(int id,int first,std::size_t n){return id>=first&&z(id-first)<n?id-first:-1;}
 void addForm(){if(!form_||!IsWindowEnabled(item(FormAdd)))return;plan(formSteps());SetFocus(map_);}
 void closeForm(){form_=false;update();SetFocus(map_);}
 void command(int id,int event,HWND from){
  if(event==BN_CLICKED&&id!=Apply&&!review_.empty()){review_.clear();update();} /* the plan may change now */
  if(from&&event==BN_SETFOCUS&&id>=DiskCard){reveal(from);return;}
  if(((id==SizeEdit||id==NameEdit)&&event==EN_CHANGE)||((id==FsBox||id==LetterBox)&&event==CBN_SELCHANGE)){check();return;}
  if(id==IDOK){addForm();return;}
  if(id==IDCANCEL){if(form_)closeForm();return;}
  if(event!=BN_CLICKED||!from)return;
  int i;
  if((i=within(id,Chip,steps().size()))>=0){steps()=without(drive()->now,steps(),z(i));form_=false;chooseBlock();update();SetFocus(steps().empty()?map_:chips_[0]);}
  else if((i=within(id,Tile,actions_.size()))>=0){const auto a=actions_[z(i)];if(!a.on)return;if(a.what==Do::Delete||a.what==Do::Clean||a.what==Do::Initialise){plan({sample(chosen(),a.what,a.style)});SetFocus(map_);}else openForm(a.what);}
  else if((i=within(id,RowAdd,advice_.size()))>=0){auto fix=advice_[z(i)].fix;for(auto& s:fix)if(s.what==Do::Create&&!s.letter)s.letter=freeLetter();plan(std::move(fix));SetFocus(map_);}
  else if((i=within(id,DiskCard,drives_.size()))>=0){disk_=i;at_=0;form_=before_=false;notice_.clear();chooseBlock();update();}
  else switch(id){
  case Toggle:before_=!before_;update();break;
  case Refresh:refresh();break;
  case FormAdd:addForm();break;
  case FormBack:closeForm();break;
  case Clear:steps().clear();form_=before_=false;chooseBlock();update();SetFocus(map_);break;
  case Apply:apply();break;
  default:break;
  }
 }
 // The disks are read again first, so the review shows what is on them now. take() opens it.
 void apply(){
  if(working_){stop_=true;EnableWindow(GetDlgItem(root_,Apply),FALSE);return;}
  const auto* d=drive();if(!d||!hooks_.apply||steps().empty())return;
  review_=key(*d);refresh();update();
 }
 // Review, then the work on its own thread. The page stays as it is until the worker reports.
 void review(){
  const auto* d=drive();if(!d||steps().empty())return;
  const auto reviewed=*d;const auto s=steps();const auto gone=lost(d->now,s);const auto count=std::to_wstring(s.size())+(s.size()==1?L" change":L" changes"),which=L"Disk "+std::to_wstring(d->number)+L", "+d->model;
  std::wstring text=which+L"\n"+sizeText(d->now.bytes)+L" "+d->bus+L", serial "+(d->serial.empty()?L"unknown":d->serial)+L"\n\n";
  if(gone.empty())text+=L"No files are erased by this plan.";else{text+=L"Everything on these partitions is erased and cannot be brought back:";for(const auto* b:gone)text+=L"\n\x2022 "+name(*b)+L", "+sizeText(b->length)+(b->used?L", "+sizeText(b->used)+L" used":L"")+(b->holdsWindows?L", holds Windows":b->locked?L", BitLocker":L"");}
  for(const auto& one:s)if(one.what==Do::Shrink||one.what==Do::Extend){text+=L"\n\nChanging the size keeps the files, but a power cut in the middle can damage them. Have a backup.";break;}
  SYSTEM_POWER_STATUS power{};if(GetSystemPowerStatus(&power)&&power.ACLineStatus==0)text+=L"\n\nThis PC runs on battery. Plug it in first.";
  std::wstring list;for(std::size_t i=0;i<s.size();++i)list+=(i?L"\n":L"")+std::to_wstring(i+1)+L". "+chipText(static_cast<int>(i));
  if(!hooks_.confirm(root_,L"Apply "+count+L" to disk "+std::to_wstring(d->number)+L"?",text+L"\n\n"+list,L"",gone.empty()?L"Apply":L"Erase and apply"))return;
  d=drive(); /* the dialog ran messages: another disk may be shown now */
  if(!d||working_||reading_||key(*d)!=key(reviewed)||d->layout!=reviewed.layout||steps().size()!=s.size()){hooks_.tell(root_,L"Nothing was changed",L"The disks changed while the review was open. Check the plan and review it again.",false);return;}
  working_=true;stop_=form_=before_=false;step_=0;outcome_={};if(hooks_.working)hooks_.working(true);update();
  writer_=std::thread([this,run=hooks_.apply,copy=reviewed,s,root=root_]{Outcome o;try{o=run(copy,s,[this,root](std::size_t i){PostMessageW(root,StepNow,WPARAM(i),0);return !stop_.load();});}catch(const std::exception&){o.error=L"Something went wrong, so Fixmere stopped. Refresh to see what is on the disk.";}outcome_=std::move(o);PostMessageW(root,ApplyDone,0,0);});
 }
 void applied(){
  if(writer_.joinable())writer_.join();
  const auto o=std::move(outcome_);const auto total=steps().size();std::wstring list;for(std::size_t i=0;i<o.done;++i)list+=L"\n\x2022 "+chipText(static_cast<int>(i));
  working_=stop_=false;steps().clear();notice_=o.ok()?L"Done. "+std::to_wstring(total)+(total==1?L" change was":L" changes were")+L" applied.":L"";if(hooks_.working)hooks_.working(false);chooseBlock();update();refresh();SetFocus(map_);
  if(!o.ok())hooks_.tell(root_,o.stopped?L"Stopped as you asked":L"The plan was not finished",(o.stopped?std::wstring(L"The rest of the plan was not carried out."):o.error)+(o.done?L"\n\nDone before that:"+list:L""),false);
 }
 bool draw(DRAWITEMSTRUCT* p){
  const auto paint=[&](auto how){ui::buffered(p,how);return true;};const int id=static_cast<int>(p->CtlID);int i;
  if((i=within(id,Chip,steps().size()))>=0)return paint([&](DRAWITEMSTRUCT* q){drawChip(q,i);});
  if((i=within(id,Tile,actions_.size()))>=0)return paint([&](DRAWITEMSTRUCT* q){drawTile(q,actions_[z(i)]);});
  if((i=within(id,Row,rowCount()))>=0)return paint([&](DRAWITEMSTRUCT* q){drawRow(q,i);});
  if((i=within(id,DiskCard,drives_.size()))>=0)return paint([&](DRAWITEMSTRUCT* q){drawDisk(q,i);});
  return ui::drawButton(reinterpret_cast<LPARAM>(p));
 }
 void take(){
  if(reader_.joinable())reader_.join();
  if(working_){reading_=false;return;} /* the worker reads for itself; the page reads again when it is done */
  reading_=false;const auto got=std::move(fresh_);if(closing_){closeNow();return;}if(again_||!got){again_=false;refresh();return;}
  const auto keep=drive()?key(*drive()):std::wstring();std::map<std::wstring,std::wstring> layouts;for(const auto& d:drives_)layouts[key(d)]=d.layout;
  drives_=std::move(got->drives);if(!got->error.empty())notice_=got->error;
  // A plan is only good for the disk it was made for.
  for(auto i=plans_.begin();i!=plans_.end();){const auto d=std::find_if(drives_.begin(),drives_.end(),[&](const Drive& x){return key(x)==i->first;});if(d!=drives_.end()&&d->layout==layouts[i->first]&&replay(d->now,i->second).ok()){++i;continue;}if(!i->second.empty())notice_=L"A disk changed, so its planned changes were removed.";i=plans_.erase(i);}
  disk_=-1;for(std::size_t i=0;i<drives_.size();++i)if(key(drives_[i])==keep)disk_=static_cast<int>(i);
  if(disk_<0){disk_=drives_.empty()?-1:0;at_=0;form_=false;}
  const auto was=at_;chooseBlock();if(at_!=was||!chosen().length)form_=false;
  const auto asked=std::exchange(review_,{});update();check();
  if(!asked.empty()&&drive()&&key(*drive())==asked&&IsWindowVisible(root_))review();
 }
 void closeNow(){PostMessageW(GetAncestor(root_,GA_ROOT),WM_CLOSE,0,0);}
 LRESULT message(HWND w,UINT m,WPARAM a,LPARAM b){
  if(LRESULT painted=0;ui::paintSurface(w,m,painted))return painted;
  switch(m){
  case WM_SIZE:if(w==root_)relayout();return 0;
  case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:return ui::color(reinterpret_cast<HDC>(a),reinterpret_cast<HWND>(b));
  case WM_DRAWITEM:if(draw(reinterpret_cast<DRAWITEMSTRUCT*>(b)))return TRUE;break;
  case WM_COMMAND:command(LOWORD(a),HIWORD(a),reinterpret_cast<HWND>(b));return 0;
  case WM_MOUSEWHEEL:{if(!range_)return 0;UINT lines=3;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);const int by=GET_WHEEL_DELTA_WPARAM(a);target_=std::clamp(target_+MulDiv(-by,lines==WHEEL_PAGESCROLL?240:static_cast<int>(lines)*24,WHEEL_DELTA),0,range_);if(!ui::glideOn()||by%WHEEL_DELTA)scrollTo(target_);else SetTimer(view_,Wheel,10,nullptr);return 0;}
  case WM_TIMER:if(a==Wheel){scrollTo(ui::glideStep(scroll_,target_));if(scroll_==target_)KillTimer(w,Wheel);return 0;}break;
  case WM_VSCROLL:{SCROLLINFO s{sizeof(s),SIF_ALL};GetScrollInfo(view_,SB_VERT,&s);int to=scroll_;switch(LOWORD(a)){case SB_LINEUP:to-=24;break;case SB_LINEDOWN:to+=24;break;case SB_PAGEUP:to-=static_cast<int>(s.nPage);break;case SB_PAGEDOWN:to+=static_cast<int>(s.nPage);break;case SB_THUMBTRACK:case SB_THUMBPOSITION:to=s.nTrackPos;break;case SB_TOP:to=0;break;case SB_BOTTOM:to=range_;break;default:return 0;}target_=std::clamp(to,0,range_);scrollTo(target_);return 0;}
  case ReadDone:take();return 0;
  case StepNow:step_=a;for(const HWND c:chips_)InvalidateRect(c,nullptr,FALSE);return 0;
  case ApplyDone:applied();return 0;
  case ReclaimDone:{const std::unique_ptr<Reclaim> got(reinterpret_cast<Reclaim*>(b));if(asker_.joinable())asker_.join();if(closing_){closeNow();return 0;}for(auto& d:drives_)if(key(d)==got->key)for(auto& p:d.now.parts)if(p.start==got->start)p.reclaimable=got->bytes;collect();check();return 0;}
  case WM_DESTROY:if(w==root_){if(reader_.joinable())reader_.join();stop_=true;if(writer_.joinable())writer_.join();if(asker_.joinable())asker_.join();MSG late{};while(PeekMessageW(&late,root_,ReclaimDone,ReclaimDone,PM_REMOVE))delete reinterpret_cast<Reclaim*>(late.lParam);}return 0;
  }
  return DefWindowProcW(w,m,a,b);
 }
 static Page* attach(HWND w,UINT m,LPARAM b){if(m==WM_NCCREATE)SetWindowLongPtrW(w,GWLP_USERDATA,LONG_PTR(reinterpret_cast<CREATESTRUCTW*>(b)->lpCreateParams));return of(w);}
 static LRESULT CALLBACK proc(HWND w,UINT m,WPARAM a,LPARAM b){auto* p=attach(w,m,b);return p?p->message(w,m,a,b):DefWindowProcW(w,m,a,b);}
 static LRESULT CALLBACK mapProc(HWND w,UINT m,WPARAM a,LPARAM b){auto* p=attach(w,m,b);return p?p->mapMessage(w,m,a,b):DefWindowProcW(w,m,a,b);}
public:
 Page()=default;Page(const Page&)=delete;Page& operator=(const Page&)=delete;
 HWND window()const{return root_;}
 HWND view()const{return view_;}
 bool reading()const{return reading_;}
 bool working()const{return working_;}
 // True while Windows still has to answer. The caller hides its window; it gets WM_CLOSE again after the answer.
 bool closeLater(){closing_=reading_||asker_.joinable();return closing_;}
 const std::vector<Step>& planOf(){return steps();}
 // The parent has called ui::init. Starts reading the disks at once.
 HWND create(HWND parent,Hooks hooks={}){
  hooks_=std::move(hooks);const HINSTANCE app=GetModuleHandleW(nullptr);WNDCLASSW c{};c.hInstance=app;c.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));c.lpfnWndProc=proc;c.lpszClassName=L"FixmerePartitions";RegisterClassW(&c);c.lpfnWndProc=mapProc;c.lpszClassName=L"FixmerePartitionMap";RegisterClassW(&c);
  root_=CreateWindowExW(WS_EX_CONTROLPARENT,L"FixmerePartitions",L"Partitions",WS_CHILD|WS_CLIPCHILDREN,0,0,1,1,parent,nullptr,app,this);if(!root_)return nullptr;
  const HWND view=CreateWindowExW(WS_EX_CONTROLPARENT,L"FixmerePartitions",L"",WS_CHILD|WS_VISIBLE|WS_CLIPCHILDREN|WS_VSCROLL,0,0,1,1,root_,nullptr,app,this);ui::surface(root_);ui::surface(view);ui::modern(view);
  const auto label=[&](int id,const wchar_t* s,HFONT f=nullptr,bool quiet=false){const HWND w=ui::text(view,s,id,f);if(quiet)ui::secondary(w);};
  const auto edit=[&](int id,WPARAM limit){const HWND w=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_AUTOHSCROLL,0,0,1,1,view,HMENU(INT_PTR(id)),app,nullptr);SendMessageW(w,WM_SETFONT,WPARAM(ui::body),FALSE);SendMessageW(w,EM_LIMITTEXT,limit,0);ui::field(w);};
  const auto combo=[&](int id){const HWND w=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWNLIST,0,0,1,1,view,HMENU(INT_PTR(id)),app,nullptr);SendMessageW(w,WM_SETFONT,WPARAM(ui::body),FALSE);ui::dropdown(w);SendMessageW(w,CB_SETITEMHEIGHT,WPARAM(-1),ui::d(28));};
  label(MapTitle,L"Disk",ui::section);ui::button(view,L"Show now",Toggle);ui::button(view,L"Refresh",Refresh);
  map_=CreateWindowExW(0,L"FixmerePartitionMap",L"Disk map",WS_CHILD|WS_VISIBLE|WS_TABSTOP,0,0,1,1,view,HMENU(INT_PTR(Map)),app,this);
  label(PartTitle,L"",ui::section);label(PartSub,L"",nullptr,true);label(SuggestTitle,L"Fixmere suggests",ui::section);label(SuggestSub,L"Found by checking this disk. Add puts it in the plan.",ui::captionFont,true);
  label(FormTitle,L"",ui::section);label(SizeLabel,L"Size");edit(SizeEdit,20);label(SizeNote,L"",ui::captionFont,true);label(FsLabel,L"File system");combo(FsBox);label(NameLabel,L"Name");edit(NameEdit,32);label(LetterLabel,L"Letter");combo(LetterBox);label(FormWhy,L"",ui::captionFont,true);ui::button(view,L"Add to plan",FormAdd,true);ui::button(view,L"Back",FormBack);
  ui::text(root_,L"Planned",PlanTitle,ui::section);ui::secondary(ui::text(root_,L"",PlanNote));ui::button(root_,L"Clear",Clear);ui::button(root_,L"Review and apply",Apply,true);
  view_=view;ui::named(item(SizeEdit),L"Size");ui::named(item(FsBox),L"File system");ui::named(item(NameEdit),L"Name");ui::named(item(LetterBox),L"Drive letter");refresh();return root_;
 }
 void refresh(){
  if(working_)return;
  if(reading_){again_=true;return;}
  reading_=true;fresh_=std::make_shared<Read>();
  reader_=std::thread([read=hooks_.read,out=fresh_,root=root_]{try{out->drives=read();}catch(const std::exception&){out->error=L"Windows did not list the disks. Press Refresh to try again.";}PostMessageW(root,ReadDone,0,0);});
  if(drives_.empty())update();
 }
 // After ui::changeDpi or a colour change on the parent: the fonts were made again.
 void restyle(){
  if(!view_)return;
  for(const HWND parent:{root_,view_})for(HWND c=GetWindow(parent,GW_CHILD);c;c=GetWindow(c,GW_HWNDNEXT)){const int id=GetDlgCtrlID(c);const HFONT f=id==MapTitle||id==PartTitle||id==FormTitle||id==SuggestTitle||id==PlanTitle?ui::section:id==SuggestSub||id==SizeNote||id==FormWhy?ui::captionFont:ui::body;SendMessageW(c,WM_SETFONT,WPARAM(f),FALSE);}
  for(const int id:{FsBox,LetterBox})SendMessageW(item(id),CB_SETITEMHEIGHT,WPARAM(-1),ui::d(28));
  update();
 }
};
}
