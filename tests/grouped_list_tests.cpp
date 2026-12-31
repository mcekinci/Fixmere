#define UNICODE
#define _UNICODE
#include "../src/grouped_list.hpp"
#include <cstdio>

int main(){
 int failures=0;
 const auto check=[&](bool ok,const char* message){if(!ok){std::puts(message);++failures;}};
 INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_LISTVIEW_CLASSES};
 if(!InitCommonControlsEx(&controls))return 2;
 HWND parent=CreateWindowW(L"STATIC",L"",WS_OVERLAPPED,0,0,400,120,nullptr,nullptr,nullptr,nullptr);
 if(!parent)return 2;
 ui::init(parent,96);
 HWND list=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT,0,0,400,120,parent,nullptr,nullptr,nullptr);
 if(!list){DestroyWindow(parent);ui::cleanup();return 2;}
 ui::polishList(list);
 const COLORREF stale=RGB(1,2,3);
 ListView_SetBkColor(list,stale);ListView_SetTextBkColor(list,stale);ListView_SetTextColor(list,stale);
 ui::changeDpi(parent,MAKELONG(96,96),0);
 check(ListView_GetBkColor(list)==ui::white&&ListView_GetTextBkColor(list)==ui::white&&ListView_GetTextColor(list)==ui::ink,
       "FAIL list body palette refreshes with the header");
#ifdef FIXMERE_FORCE_HC
 check(ui::highContrast&&ui::white==GetSysColor(COLOR_WINDOW)&&ui::ink==GetSysColor(COLOR_WINDOWTEXT),
       "FAIL forced High Contrast uses Windows colors");
#endif
 ui::highContrast=false;
 LVCOLUMNW column{};column.mask=LVCF_WIDTH;column.cx=150;
 ListView_InsertColumn(list,0,&column);ListView_InsertColumn(list,1,&column);
 LVITEMW item{};item.mask=LVIF_TEXT;item.pszText=const_cast<wchar_t*>(L"Memory");ListView_InsertItem(list,&item);
 ListView_SetItemText(list,0,1,const_cast<wchar_t*>(L"Unavailable"));
 {
  // The place below the last row is one plain rectangle, also with groups; an empty list keeps its own text.
  RECT row{},client{},below{};GetClientRect(list,&client);ListView_GetItemRect(list,0,&row,LVIR_BOUNDS);
  below=ui::emptyBelowRows(list);
  check(below.top==row.bottom&&below.bottom==client.bottom&&below.left==0&&below.right==client.right,"FAIL the part below the last row");
  grouped::enable(list);grouped::add(list,1,L"First");grouped::add(list,2,L"Second",true);
  LVITEMW in{};in.mask=LVIF_GROUPID;in.iGroupId=1;ListView_SetItem(list,&in);
  LVITEMW next{};next.mask=LVIF_TEXT|LVIF_GROUPID;next.iItem=1;next.iGroupId=2;next.pszText=const_cast<wchar_t*>(L"Folded");ListView_InsertItem(list,&next);
  SetWindowPos(list,nullptr,0,0,400,400,SWP_NOMOVE|SWP_NOZORDER);
  RECT last{};ListView_GetGroupRect(list,2,LVGGR_GROUP,&last);below=ui::emptyBelowRows(list);
  check(last.bottom>0&&below.top==last.bottom,"FAIL a folded last group keeps its header");
  ListView_DeleteItem(list,1);ListView_RemoveAllGroups(list);ListView_EnableGroupView(list,FALSE);SetWindowPos(list,nullptr,0,0,400,120,SWP_NOMOVE|SWP_NOZORDER);
  HWND none=CreateWindowW(WC_LISTVIEWW,L"",WS_CHILD|LVS_REPORT,0,0,400,120,parent,nullptr,nullptr,nullptr);
  below=ui::emptyBelowRows(none);check(IsRectEmpty(&below),"FAIL a list without rows is left to Windows");DestroyWindow(none);
 }
 HDC dc=CreateCompatibleDC(nullptr);
 HBITMAP bitmap=CreateBitmap(400,120,1,32,nullptr);
 auto old=SelectObject(dc,bitmap);
 NMLVCUSTOMDRAW notification{};notification.nmcd.hdr.hwndFrom=list;notification.nmcd.hdr.code=NM_CUSTOMDRAW;
 notification.nmcd.dwDrawStage=CDDS_ITEMPREPAINT|CDDS_SUBITEM;notification.nmcd.hdc=dc;notification.iSubItem=1;
 const auto resultFor=[&](int col,int width){
  notification.iSubItem=col;
  ListView_SetColumnWidth(list,col,width);
  LRESULT result=0;
  grouped::drawStatus(reinterpret_cast<LPARAM>(&notification),result,list,col,[](int){return 3;});
  return result;
 };
 check(resultFor(1,20)==CDRF_DODEFAULT,"FAIL narrow status falls back to native text");
 check(resultFor(1,150)==CDRF_SKIPDEFAULT,"FAIL wide status paints a pill");
 check(resultFor(0,20)==CDRF_DODEFAULT,"FAIL first-column pill respects its own width");
 check(resultFor(0,150)==CDRF_SKIPDEFAULT,"FAIL wide first column paints a pill");
 ListView_SetItemText(list,0,1,const_cast<wchar_t*>(L""));
 check(resultFor(1,150)==CDRF_DODEFAULT,"FAIL empty status uses native drawing");
 for(bool contrast:{false,true}){
  ui::highContrast=contrast;progress_card::Style style;style.highContrast=contrast;
  for(int level=-1;level<=4;++level){
   COLORREF listTint,listInk,cardTint,cardInk;
   ui::tone(level,listTint,listInk);progress_card::tone(style,level,cardTint,cardInk);
   check(listTint==cardTint&&listInk==cardInk,"FAIL shared and progress card tones agree");
  }
 }
 SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);DestroyWindow(parent);ui::cleanup();
 if(!failures)std::puts("PASS report list palette and status pills");
 return failures?1:0;
}
