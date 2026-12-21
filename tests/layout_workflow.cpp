#include "app/layout_controller.h"
#include <cstdio>
#include "windows/ratios.h"
using namespace ferry;
using namespace ferry::layout;
namespace {
Controller* controller{};
int failures{};
void CALLBACK onMove(HWINEVENTHOOK,DWORD event,HWND h,LONG,LONG,DWORD,DWORD) {
    if(controller) controller->event(event,h);
}
HWND refuse{},observe{};
int writes{};
void check(bool ok,const char* what) {
    std::printf("%s %s\n",ok?"PASS":"FAIL",what);
    std::fflush(stdout);
    failures+=!ok;
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_TIMER && controller) controller->timer(w);
    if(msg==WM_WINDOWPOSCHANGING && h==observe && !(reinterpret_cast<WINDOWPOS*>(l)->flags&SWP_NOSIZE))
        ++writes;
    if(msg==WM_WINDOWPOSCHANGING && h==refuse)
        reinterpret_cast<WINDOWPOS*>(l)->flags|=SWP_NOMOVE|SWP_NOSIZE;
    return DefWindowProcW(h,msg,w,l);
}
void pump(int ms=120) {
    auto start=GetTickCount64();
    do {
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {TranslateMessage(&m); DispatchMessageW(&m);}
        Sleep(2);
    } while(GetTickCount64()-start<ULONGLONG(ms));
}
HWND panel() {
    HWND h=FindWindowW(L"PaneFerry.Layout",nullptr);
    DWORD pid{};
    GetWindowThreadProcessId(h,&pid);
    return pid==GetCurrentProcessId()?h:nullptr;
}
bool above(HWND a,HWND b) {
    for(auto h=GetTopWindow(nullptr);h;h=GetWindow(h,GW_HWNDNEXT)) {
        if(h==a) return true;
        if(h==b) return false;
    }
    return false;
}
void raiseWindow(HWND h) {
    SetWindowPos(h,HWND_TOP,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE);
}
int row(const wchar_t* name) {
    for(int i=0;i<pageSize;++i) {
        wchar_t title[256]{};
        GetDlgItemTextW(panel(),Choice+i,title,256);
        if(wcscmp(title,name)==0) return Choice+i;
    }
    return -1;
}
bool dragControl(int source,int slot) {
    auto owner=panel();
    if(!owner || source<0) return false;
    HWND item=GetDlgItem(owner,source),cell=GetDlgItem(owner,Cell+slot);
    RECT rect{};
    if(!item || !cell || !GetWindowRect(cell,&rect)) return false;
    POINT target{(rect.left+rect.right)/2,(rect.top+rect.bottom)/2};
    ScreenToClient(owner,&target);
    SendMessageW(item,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(11,11));
    SendMessageW(owner,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(target.x,target.y));
    SendMessageW(owner,WM_LBUTTONUP,0,MAKELPARAM(target.x,target.y));
    pump(200);
    return true;
}
void test(HKEY root,const std::vector<Screen>& list) {
    WNDCLASSW c{};
    c.lpszClassName=L"PaneFerry.Workflow.Test";
    c.lpfnWndProc=proc;c.hInstance=GetModuleHandleW(nullptr);
    RegisterClassW(&c);
    auto create=[&](const wchar_t* name) {
        HWND h=CreateWindowExW(0,c.lpszClassName,name,WS_OVERLAPPEDWINDOW,
            list.front().work.l+120,list.front().work.t+90,510,400,nullptr,nullptr,c.hInstance,nullptr);
        ShowWindow(h,SW_SHOWNOACTIVATE);
        return h;
    };
    auto a=create(L"PaneFerry workflow A");
    auto b=create(L"PaneFerry workflow B");
    Catalog catalog; Keyboard keys;
    check(catalog.initialize(),"initialize catalog");
    for(int i=0;i<80 && (!catalog.eligible(a) || !catalog.eligible(b));++i) pump(25);
    Controller instance(catalog,keys,root);
    controller=&instance;
    bool listening=false;
    instance.start(a,[&]{listening=instance.wantsMouse();});
    catalog.foreground(a);
    catalog.foreground(b);
    catalog.refresh();
    constexpr auto first=L"Canvas";
    constexpr auto second=L"设计稿";
    auto labelB=[&](const wchar_t* alias) {
        for(auto& item:catalog.windows()) if(item.root==b) return catalog.setAlias(item,alias);
        return false;
    };
    check(labelB(second),"set the task switcher alias for window B");
    auto halves=zones(list.front().work,preset(Pattern::split));
    auto originalA=Snapshot::read(a),originalB=Snapshot::read(b);
    position(a,halves[0]);position(b,halves[1]);pump();
    auto exchange=[&](HWND h,int slot,int delay) {
        auto dest=halves[slot];
        POINT pt{(dest.l+dest.r)/2,dest.t+110};
        instance.event(EVENT_SYSTEM_MOVESIZESTART,h);
        instance.sampleDrag(pt,true,false);
        instance.mouseUp(pt,true);
        instance.event(EVENT_SYSTEM_MOVESIZEEND,h);
        if(delay) pump(delay);
    };
    exchange(a,1,170);
    check(closeTo(visibleBox(a),halves[1]) && closeTo(visibleBox(b),halves[0]),"pre-aligned halves exchange left to right");
    exchange(a,0,170);
    check(closeTo(visibleBox(a),halves[0]) && closeTo(visibleBox(b),halves[1]),"pre-aligned halves exchange right back to left");
    instance.reset();
    auto delayed=halves[1];
    delayed.l-=delayed.width()/10;
    delayed.r=delayed.l+halves[1].width();
    position(b,delayed);pump(55);
    exchange(b,0,175);
    check(closeTo(visibleBox(b),halves[0]) && closeTo(visibleBox(a),halves[1]),
          "delayed first move still gives peer the exact right half");
    instance.reset();
    instance.move(Action::left,b);pump(130);
    exchange(b,1,180);
    check(closeTo(visibleBox(b),halves[1]) && closeTo(visibleBox(a),halves[0]),
          "recover an aligned peer missing from one slot");
    instance.reset();
    originalA.undo();originalB.undo();pump();
    auto cover=create(L"PaneFerry workflow cover");
    raiseWindow(cover);
    instance.open(a,false);pump();
    check(keys.layoutOpen && panel() && IsWindowVisible(panel()),"visible layout panel");
    check(row(first)>=0 && row(L"Canvas file manager")<0,"grid uses product name instead of the file description");
    int indexB=row(second);
    check(indexB>=0 && row(L"Canvas · 设计稿")<0,"custom alias is the entire grid heading");
    auto grid=[] {
        RECT one{},two{};
        return GetWindowRect(GetDlgItem(panel(),Choice),&one) && GetWindowRect(GetDlgItem(panel(),Choice+1),&two) &&
               one.top==two.top && one.right<two.left;
    };
    check(grid() && GetDlgItem(panel(),Cell+1),"thumbnail grid and drop targets visible together on entry");
    RECT bounds{},tile{};
    GetWindowRect(panel(),&bounds);
    GetWindowRect(GetDlgItem(panel(),Choice),&tile);
    auto work=list[0].work;
    double scale=std::min({list[0].dpi/96.,(work.width()-12)/1228.,(work.height()-12)/664.});
    check(tile.bottom-tile.top>=150*scale && tile.right-tile.left>=215*scale &&
          bounds.left>=work.l && bounds.right<=work.r && bounds.top>=work.t && bounds.bottom<=work.b,
          "large grid cards fit on this monitor");
    instance.mouseDown({tile.left+5,tile.top+5});
    instance.mouseDown({bounds.left+12,bounds.bottom-12});pump(30);
    check(listening && keys.layoutOpen,"clicks inside the editor do not dismiss it");
    POINT outside{bounds.left-2,bounds.top+15};
    SendDlgItemMessageW(panel(),Choice,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(6,6));
    instance.mouseDown(outside);
    SendMessageW(panel(),WM_CANCELMODE,0,0);pump(30);
    check(keys.layoutOpen,"ignore additional outside press during a drag");
    auto foreground=GetForegroundWindow();
    instance.mouseDown(outside);pump(40);
    check(!listening && !keys.layoutOpen && !IsWindowVisible(panel()) && GetForegroundWindow()==foreground,
          "outside press dismisses without a foreground change or reactivation");
    instance.open(a,false);
    instance.mouseDown(outside);
    instance.close();
    instance.open(a,false);pump(40);
    check(keys.layoutOpen && listening,"late outside press cannot dismiss a subsequent session");
    SendDlgItemMessageW(panel(),ListView,BM_CLICK,0,0);
    check(!grid() && row(second)==indexB,"list view keeps the same alias");
    check(labelB(L"新设计"),"edit the task switcher alias");
    instance.catalogChanged();
    check(row(L"新设计")==indexB && row(second)<0,"renaming updates the right window in place");
    check(labelB(L""),"clear the task switcher alias");
    instance.catalogChanged();
    wchar_t heading[128]{};
    GetDlgItemTextW(panel(),indexB,heading,128);
    check(wcscmp(heading,first)==0,"clearing alias restores the product name");
    check(labelB(second),"restore the alias");
    instance.catalogChanged();
    instance.key(VK_ESCAPE);
    instance.open(a,false);pump();
    check(!grid() && row(second)>=0,"view choice remembered on reopen");
    SendDlgItemMessageW(panel(),GridView,BM_CLICK,0,0);
    check(grid() && row(second)>=0,"return to thumbnail grid");
    for(int k='1';k<='8';++k) {
        instance.key(k);
        auto expected=zones(list[0].work,preset(Pattern(k-'1'))).size();
        check(GetDlgItem(panel(),Cell+int(expected)-1) && !GetDlgItem(panel(),Cell+int(expected)),"template zone count");
    }
    instance.key('3');
    RECT z{};
    GetWindowRect(GetDlgItem(panel(),Cell),&z);
    POINT start{z.right+MulDiv(4,GetDpiForWindow(panel()),96),(z.top+z.bottom)/2};
    ScreenToClient(panel(),&start);
    LPARAM shift=MAKELPARAM(start.x+38,start.y);
    SendMessageW(panel(),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start.x,start.y));
    SendMessageW(panel(),WM_MOUSEMOVE,MK_LBUTTON,shift);
    SendMessageW(panel(),WM_LBUTTONUP,0,shift);
    RECT changed{};
    GetWindowRect(GetDlgItem(panel(),Cell),&changed);
    check(changed.right>z.right+25,"dragging preview changes the draft ratio");
    instance.key('R');
    instance.key(VK_RIGHT);
    instance.key(VK_RETURN);pump(220);
    check(closeTo(visibleBox(a),halves[1]),"keyboard places window in right region");
    check(above(a,cover),"placement visible above unrelated window while panel is open");
    check(keys.layoutOpen && GetDlgItem(panel(),Choice),"remaining slot shows candidates");
    auto away=list.back().work;
    instance.mouseDown({away.l+2,away.t+2});pump(90);
    check(!listening && !keys.layoutOpen && closeTo(visibleBox(a),halves[1]),
          "outside press on last display retains completed placement");
    instance.open(a,false);
    check(grid() && dragControl(row(second),0) && keys.layoutOpen && closeTo(visibleBox(b),halves[0]),
          "drag from grid to vacancy without opening another page");
    GetDlgItemTextW(panel(),Cell,heading,128);
    check(wcscmp(heading,second)==0,"placed cell uses the same task switcher alias");
    check(dragControl(Cell,1) && closeTo(visibleBox(b),halves[1]) && closeTo(visibleBox(a),halves[0]),
          "drag occupied cells to exchange after filling layout");
    SendDlgItemMessageW(panel(),ListView,BM_CLICK,0,0);
    check(!grid() && dragControl(row(first),1) && closeTo(visibleBox(b),halves[0]) && closeTo(visibleBox(a),halves[1]),
          "drag a placed row onto another member");
    SendMessageW(panel(),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start.x,start.y));
    SendMessageW(panel(),WM_MOUSEMOVE,MK_LBUTTON,shift);pump(95);
    check(visibleBox(b).r>halves[0].r+15 && visibleBox(b).r==visibleBox(a).l,"divider updates both real windows before release");
    SendMessageW(panel(),WM_CANCELMODE,0,0);pump(120);
    check(closeTo(visibleBox(b),halves[0]) && closeTo(visibleBox(a),halves[1]),"cancel divider restores original split");
    raiseWindow(cover);
    instance.key(VK_ESCAPE);pump(80);
    check(above(a,cover) && above(b,cover),"exit brings whole layout above unrelated window");
    check(!(GetWindowLongPtrW(a,GWL_EXSTYLE)&WS_EX_TOPMOST) && !(GetWindowLongPtrW(b,GWL_EXSTYLE)&WS_EX_TOPMOST),
          "showing result does not pin windows");
    instance.open(a,false);
    instance.key('5');pump(210);
    auto rows=zones(list[0].work,preset(Pattern::rows));
    check(keys.layoutOpen && closeTo(visibleBox(b),rows[0]) && closeTo(visibleBox(a),rows[1]),
          "template switch reflows assigned windows without leaving the panel");
    raiseWindow(cover);
    instance.key('3');
    instance.key(VK_ESCAPE);pump(220);
    check(!keys.layoutOpen && closeTo(visibleBox(b),halves[0]) && closeTo(visibleBox(a),halves[1]) &&
          above(a,cover) && above(b,cover),"immediate Escape presents the verified result");
    instance.open(a,false);
    SendMessageW(panel(),WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start.x,start.y));
    SendMessageW(panel(),WM_MOUSEMOVE,MK_LBUTTON,shift);
    instance.key(VK_ESCAPE);pump(120);
    check(closeTo(visibleBox(b),halves[0]) && closeTo(visibleBox(a),halves[1]),"Escape rolls back uncommitted live resize");
    DestroyWindow(cover);
    auto area=list[0].work;
    auto left=halves[0], right=halves[1];
    left.r=right.l=area.l+area.width()*3/5;
    instance.beginDrag(b);
    position(b,left);pump(100);
    instance.sampleDrag({},false,false);
    check(closeTo(visibleBox(a),right),"other member tracks shared edge");
    instance.sampleDrag({},false,true);
    pump(240);
    check(closeTo(visibleBox(a),right) && closeTo(visibleBox(b),left),"linked resize remains after release");
    auto device=displayKey(list[0].device);
    if(!device.empty()) check(zones(area,loadSpec(root,device,Pattern::split))[0]==left,"drag saves monitor ratio");
    else std::puts("SKIP no persistent monitor identity");
    instance.beginDrag(b);
    position(b,halves[0]);pump(75);
    position(b,left);
    instance.sampleDrag({},false,true);pump(140);
    check(closeTo(visibleBox(a),right),"cancel restores neighbours");
    auto drag=[&](HWND h,Box to,bool releaseShift=false) {
        POINT pt{(to.l+to.r)/2,(to.t+to.b)/2};
        instance.beginDrag(h);
        instance.sampleDrag(pt,true,false);
        instance.sampleDrag(pt,!releaseShift,true);
        pump(200);
    };
    auto oversize=left;
    oversize.r=area.r-12;
    instance.beginDrag(b);
    position(b,oversize);
    observe=b;writes=0;
    instance.sampleDrag({},false,false);pump(95);
    check(!writes && closeTo(visibleBox(b),oversize),"no writes to the HWND under native sizing, even past neighbour minimum");
    observe=nullptr;
    position(b,left);
    instance.sampleDrag({},false,true);pump(100);
    check(closeTo(visibleBox(a),right),"returning to original boundary restores neighbour");
    instance.beginDrag(b);
    observe=a;writes=0;refuse=a;
    position(b,halves[0]);pump(125);
    check(writes==1,"stationary pointer does not repeatedly resize an unresponsive neighbour");
    observe=refuse=nullptr;
    position(b,left);instance.sampleDrag({},false,true);pump(110);
    auto corner=halves[0];corner.b-=105;
    instance.beginDrag(b);
    position(b,halves[0]);pump(65);
    position(b,corner);pump(80);
    check(closeTo(visibleBox(b),corner) && closeTo(visibleBox(a),right),"corner resize releases linkage and restores neighbour");
    instance.sampleDrag({},false,true);pump(190);
    check(closeTo(visibleBox(b),corner) && closeTo(visibleBox(a),right),"free resize stays after release");
    drag(b,left);
    auto outerEdge=left;outerEdge.l+=95;
    instance.beginDrag(b);
    position(b,outerEdge);pump(75);
    instance.sampleDrag({},false,true);pump(135);
    check(closeTo(visibleBox(b),outerEdge) && closeTo(visibleBox(a),right),"outer edge remains freely resizable");
    drag(b,left);
    check(closeTo(visibleBox(b),left),"free window can rejoin the layout");
    refuse=b;
    drag(a,left);pump(690);
    refuse=nullptr;
    check(closeTo(visibleBox(a),right) && closeTo(visibleBox(b),left),"second participant refuses, both positions recovered");
    drag(a,left);
    check(closeTo(visibleBox(a),left) && closeTo(visibleBox(b),right),"swap windows in same layout");
    auto c1=create(L"PaneFerry workflow C");
    auto floating=create(L"PaneFerry floating test");
    for(int i=0;i<80 && (!catalog.eligible(c1) || !catalog.eligible(floating));++i) pump(25);
    auto freeBox=visibleBox(floating);
    drag(floating,left,true);
    check(closeTo(visibleBox(a),left) && closeTo(visibleBox(floating),freeBox),"releasing Shift cancels snap");
    drag(floating,left);
    check(closeTo(visibleBox(a),freeBox) && closeTo(visibleBox(floating),left),"replace returns original member to floating bounds");
    if(list.size()>1) {
        instance.open(c1,false);
        instance.key(VK_TAB);
        instance.key('3');
        instance.key(VK_RETURN);
        pump(200);
        instance.key(VK_ESCAPE);
        auto secondary=zones(list[1].work,preset(Pattern::split));
        check(closeTo(visibleBox(c1),secondary[0]),"Tab places into second monitor");
        drag(c1,right);
        check(closeTo(visibleBox(c1),right) && closeTo(visibleBox(b),secondary[0]),"swap across monitors");
        instance.move(Action::next,floating);pump(240);
        check(closeTo(visibleBox(floating),secondary[1]) && closeTo(visibleBox(c1),right) && closeTo(visibleBox(b),secondary[0]),
              "command prefers free region over occupied matching index");
        drag(a,left);
        check(closeTo(visibleBox(a),left),"refill original vacancy");
        instance.move(Action::next,a);pump(240);
        check(closeTo(visibleBox(a),secondary[0]) && closeTo(visibleBox(b),left),
              "cross-screen command exchanges into destination split and respects both ratios");
        instance.move(Action::previous,a);pump(240);
        check(closeTo(visibleBox(a),left) && closeTo(visibleBox(b),secondary[0]),"reverse uses destination 60/40");
        instance.move(Action::previous,a);pump();
        check(closeTo(visibleBox(a),left),"no wrap from boundary");
    }
    instance.reset();
    position(b,freeBox);pump(80);
    instance.move(Action::left,a);pump(220);
    instance.move(Action::right,b);pump(220);
    check(closeTo(visibleBox(a),halves[0]) && closeTo(visibleBox(b),halves[1]),"keyboard half-screen placements");
    exchange(a,1,0);
    exchange(a,0,180);
    check(closeTo(visibleBox(a),halves[0]) && closeTo(visibleBox(b),halves[1]),"rapid reversal before verification timer");
    drag(a,halves[1]);
    check(closeTo(visibleBox(a),halves[1]) && closeTo(visibleBox(b),halves[0]),"swap after keyboard-only split");
    // OS event delivery, with a simulated button-up sample confined to our fixture.
    auto hook=SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART,EVENT_SYSTEM_MOVESIZEEND,nullptr,
                              onMove,GetCurrentProcessId(),0,WINEVENT_OUTOFCONTEXT);
    check(hook!=nullptr,"listen for OS move events");
    if(hook) {
        NotifyWinEvent(EVENT_SYSTEM_MOVESIZESTART,a,OBJID_WINDOW,CHILDID_SELF);
        pump(65);
        check(instance.dragging(),"system move start arms snapping");
        POINT target{halves[0].l+90,halves[0].t+80};
        auto translated=halves[1];
        translated.l-=100;translated.r-=100;
        position(a,translated);pump(60);
        instance.mouseUp(target,true);
        NotifyWinEvent(EVENT_SYSTEM_MOVESIZEEND,a,OBJID_WINDOW,CHILDID_SELF);
        pump(240);
        check(!instance.dragging() && closeTo(visibleBox(a),halves[0]) && closeTo(visibleBox(b),halves[1]),
              "mouse-up remembers held key and position until delayed OS move end");
        UnhookWinEvent(hook);
    }
    instance.reset();
    // Exercise cold-start snapping without adopting any unrelated desktop windows.
    Catalog emptyCatalog;
    check(emptyCatalog.initialize(),"initialize cold-start catalog");
    Controller cold(emptyCatalog,keys,root);
    controller=&cold;
    cold.start(a);
    cold.event(EVENT_SYSTEM_MOVESIZESTART,a);
    check(cold.dragging(),"Shift drag can start before opening panel");
    cold.mouseUp({right.r-40,right.t+80},true);
    cold.event(EVENT_SYSTEM_MOVESIZEEND,a);pump(240);
    check(closeTo(visibleBox(a),device.empty()?halves[1]:right),"cold snap uses local split");
    if(list.size()>1) {
        cold.move(Action::next,a);pump(240);
        auto other=zones(list[1].work,preset(Pattern::split));
        check(closeTo(visibleBox(a),other[1]),"new destination layout uses its own ratio and same slot");
    }
    cold.reset();
    DestroyWindow(c1);DestroyWindow(floating);
    controller=nullptr;
    DestroyWindow(a);DestroyWindow(b);
}
}
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto list=screens();
    if(list.empty()) return 77;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    std::wstring path=L"Software\\PaneFerry.Layout.Test."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
    HKEY root{};DWORD created{};
    if(RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,REG_OPTION_NON_VOLATILE,KEY_ALL_ACCESS,nullptr,&root,&created)
       !=ERROR_SUCCESS || created!=REG_CREATED_NEW_KEY) return 2;
    test(root,list);
    RegCloseKey(root);
    RegDeleteTreeW(HKEY_CURRENT_USER,path.c_str());
    CoUninitialize();
    return failures?1:0;
}
