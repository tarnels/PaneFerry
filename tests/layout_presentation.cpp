#include "app/layout_controller.h"
#include <cstdio>
using namespace ferry;
using namespace ferry::layout;
namespace {
constexpr wchar_t fixture[]=L"PaneFerry.Result.Fixture";
constexpr COLORREF red=RGB(208,48,40),blue=RGB(30,67,211);
COLORREF paint=RGB(55,55,55);
Controller* controller{};
int failures{};
void check(bool ok,const char* name) {
    std::printf("%s %s\n",ok?"PASS":"FAIL",name);
    std::fflush(stdout);
    failures+=!ok;
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_TIMER && controller) controller->timer(w);
    if(msg==WM_APP+1) {
        paint=COLORREF(w);
        InvalidateRect(h,nullptr,FALSE);
        UpdateWindow(h);
        return 0;
    }
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(h,&ps);
        RECT r{};GetClientRect(h,&r);
        SetDCBrushColor(dc,paint);
        FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        EndPaint(h,&ps);return 0;
    }
    if(msg==WM_DESTROY && !controller) PostQuitMessage(0);
    return DefWindowProcW(h,msg,w,l);
}
void pump(int ms=250) {
    auto end=GetTickCount64()+ms;
    do {
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {TranslateMessage(&m);DispatchMessageW(&m);}
        Sleep(2);
    } while(GetTickCount64()<end);
    DwmFlush();
}
struct Child {
    HANDLE process{};
    HWND h{};
    bool start(const wchar_t* color) {
        wchar_t path[32768]{};
        GetModuleFileNameW(nullptr,path,32768);
        auto cmd=L"\""+std::wstring(path)+L"\" "+color;
        STARTUPINFOW si{sizeof(si)};
        PROCESS_INFORMATION pi{};
        if(!CreateProcessW(path,cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)) return false;
        CloseHandle(pi.hThread);process=pi.hProcess;
        for(int i=0;i<120;++i) {
            Sleep(20);
            while((h=FindWindowExW(nullptr,h,fixture,nullptr))) {
                DWORD pid{};
                GetWindowThreadProcessId(h,&pid);
                if(pid==pi.dwProcessId && IsWindowVisible(h)) return true;
            }
        }
        return false;
    }
    ~Child() {
        if(h) PostMessageW(h,WM_CLOSE,0,0);
        if(process) {WaitForSingleObject(process,1500);CloseHandle(process);}
    }
};
bool pixelAt(int x,int y,COLORREF expected) {
    HDC dc=GetDC(nullptr);
    COLORREF value=GetPixel(dc,x,y);
    ReleaseDC(nullptr,dc);
    auto sameChannel=[](int a,int b){return std::abs(a-b)<42;};
    if(sameChannel(GetRValue(value),GetRValue(expected)) && sameChannel(GetGValue(value),GetGValue(expected)) &&
       sameChannel(GetBValue(value),GetBValue(expected))) return true;
    std::printf("pixel %06lx expected %06lx\n",value,expected);
    return false;
}
bool pixel(Box cell,COLORREF expected,bool right=false) {
    return pixelAt(right?cell.r-75:cell.l+75,cell.t+78,expected);
}
HWND card() {
    HWND h=FindWindowW(L"PaneFerry.DragCard",nullptr);
    DWORD pid{};GetWindowThreadProcessId(h,&pid);
    return pid==GetCurrentProcessId() && IsWindowVisible(h)?h:nullptr;
}
bool hasImage(RECT& r) {
    return card() && GetWindowRect(card(),&r) &&
           pixelAt((r.left+r.right)/2,r.top+(r.bottom-r.top)*2/5,red);
}
void run(HKEY root,const std::vector<Screen>& screens) {
    Child a,b;
    if(!a.start(L"red") || !b.start(L"blue")) {check(false,"start independent clients");return;}
    HWND prior=GetForegroundWindow();
    auto area=screens.front().work;
    auto halves=zones(area,preset(Pattern::split));
    HWND cover=CreateWindowExW(0,fixture,L"PaneFerry background cover",WS_POPUP,
        area.l,area.t,area.width(),area.height(),nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto obscure=[&] {
        constexpr UINT flags=SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW;
        SetWindowPos(cover,HWND_TOPMOST,0,0,0,0,flags);
        SetWindowPos(cover,HWND_NOTOPMOST,0,0,0,0,flags);
        pump(75);
    };
    Catalog catalog;Keyboard keys;
    Controller instance(catalog,keys,root);
    controller=&instance;
    instance.start(cover);
    check(catalog.initialize(),"initialize desktop");
    for(int i=0;i<80 && (!catalog.eligible(a.h) || !catalog.eligible(b.h));++i) pump(25);
    instance.move(Action::left,a.h);pump(540);
    instance.move(Action::right,b.h);pump(540);
    check(closeTo(visibleBox(a.h),halves[0]) && closeTo(visibleBox(b.h),halves[1]),"both geometry requests verified");
    auto both=[&] {return pixel(halves[0],red) && pixel(halves[1],blue,true);};
    check(both(),"two independent processes painted the desktop");
    obscure();
    SetForegroundWindow(cover);pump(100);
    check(pixel(halves[0],paint) && pixel(halves[1],paint,true),"unrelated covering window in front");
    catalog.foreground(b.h);
    catalog.foreground(a.h);
    instance.open(a.h,false);pump(380);
    check(keys.layoutOpen && both(),"opening editor immediately reveals both occupied cells");
    HWND panel=FindWindowW(L"PaneFerry.Layout",nullptr);
    DWORD pid{};GetWindowThreadProcessId(panel,&pid);
    if(pid==GetCurrentProcessId() && GetDlgItem(panel,Cell+1)) {
        RECT r{};GetWindowRect(GetDlgItem(panel,Cell+1),&r);
        POINT pt{(r.left+r.right)/2,(r.top+r.bottom)/2};
        ScreenToClient(panel,&pt);
        for(int mode:{GridView,ListView}) {
            instance.key(mode);pump(110);
            if(mode==GridView) {
                RECT tile{};
                GetWindowRect(GetDlgItem(panel,Choice),&tile);
                auto x=(tile.right+tile.left)/2,dy=tile.bottom-tile.top;
                check(pixelAt(x,tile.top+dy/5,red) && pixelAt(x,tile.top+dy*3/5,red),
                      "live source fills the enlarged grid preview");
            }
            SendDlgItemMessageW(panel,Choice,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(10,10));
            check(!card(),"click does not create a drag card");
            SendMessageW(panel,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(pt.x,pt.y));
            DwmFlush();DwmFlush();
            RECT first{},next{};
            check(hasImage(first),mode==GridView?"grid drag captures red thumbnail":"list drag captures red thumbnail");
            SendMessageW(a.h,WM_APP+1,blue,0);
            SendMessageW(panel,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(pt.x-31,pt.y+18));
            DwmFlush();DwmFlush();
            check(hasImage(next) && next.left==first.left-31 && next.top==first.top+18,
                  "card follows pointer and stays frozen when source repaints");
            SendMessageW(a.h,WM_APP+1,red,0);
            SendMessageW(panel,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(-34,25));
            DwmFlush();DwmFlush();
            RECT outside{},bounds{};
            check(hasImage(outside) && GetWindowRect(panel,&bounds) && outside.left<bounds.left,
                  "card moves beyond panel bounds");
            SendMessageW(panel,WM_LBUTTONUP,0,MAKELPARAM(-34,25));
            check(!card() && keys.layoutOpen,"outside release clears card and keeps the editor open");
            pump(90);
        }
        SendDlgItemMessageW(panel,Cell,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(10,10));
        SendMessageW(panel,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(pt.x,pt.y));
        DwmFlush();DwmFlush();
        check(pixel(halves[0],blue) && pixel(halves[1],red,true),"hover shows both sides of the swap before mouse-up");
        RECT image{};
        check(hasImage(image),"dragging an occupied cell also captures a thumbnail");
        SendMessageW(panel,WM_CANCELMODE,0,0);pump(75);
        check(!card() && both(),"cancel hover restores actual desktop and removes card");
        SendDlgItemMessageW(panel,Choice,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(10,10));
        SendMessageW(panel,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(pt.x,pt.y));
        instance.key(VK_ESCAPE);pump(130);
        check(!card() && !keys.layoutOpen && both(),"Escape removes card and leaves original layout intact");
        instance.open(a.h,false);pump(220);
    } else check(false,"editor is available");
    ShowWindowAsync(a.h,SW_SHOWMINNOACTIVE);pump(130);
    obscure();
    instance.key(VK_ESCAPE);pump(510);
    check(!IsIconic(a.h) && !keys.layoutOpen && both(),"finish restores minimized client and shows both members");
    check(!(GetWindowLongPtrW(a.h,GWL_EXSTYLE)&WS_EX_TOPMOST) && !(GetWindowLongPtrW(b.h,GWL_EXSTYLE)&WS_EX_TOPMOST),
          "no client pinned above other applications");
    ShowWindowAsync(a.h,SW_SHOWNOACTIVATE);pump();
    ShowWindowAsync(b.h,SW_MAXIMIZE);
    // ShowWindowAsync only posts a request. Verify the fixture is actually
    // maximized and Windows has finished switching the foreground first.
    auto ready=[&] {
        return IsZoomed(b.h) && GetForegroundWindow() && catalog.eligible(a.h) && catalog.eligible(b.h);
    };
    for(int i=0;i<40 && !ready();++i) pump(25);
    check(ready(),"second client maximized before opening editor");
    instance.open(a.h,false);pump(480);
    check(keys.layoutOpen,"editor reopened with maximized client");
    check(!IsZoomed(b.h) && closeTo(visibleBox(b.h),halves[1]),"maximized member restored to split bounds");
    check(both(),"reopen reveals both clients after restoring maximized member");
    if(screens.size()==2) {
        instance.key(VK_TAB);pump(100);
        obscure();
        instance.key(VK_ESCAPE);pump(400);
        check(both(),"finish from another display still presents the first layout");
        Child other;
        auto left=zones(screens[1].work,preset(Pattern::split))[0];
        if(other.start(L"blue")) {
            for(int i=0;i<80 && !catalog.eligible(other.h);++i) pump(25);
            check(catalog.eligible(other.h),"client eligible before attaching to second display");
            auto initial=left;
            initial.r=left.l+left.width()*3/4;
            initial.b=left.t+left.height()*3/4;
            position(other.h,initial);pump(200);
            check(MonitorFromWindow(other.h,MONITOR_DEFAULTTONEAREST)==screens[1].handle,"client moved to second display");
            instance.move(Action::left,other.h);pump(540);
            check(closeTo(visibleBox(other.h),left),"second display half confirmed");
            ShowWindowAsync(other.h,SW_SHOWMINNOACTIVE);pump(180);
            instance.open(a.h,false);pump(160);
            check(keys.layoutOpen && IsIconic(other.h),"opening first display leaves second display alone");
            SendDlgItemMessageW(panel,VK_ESCAPE,BM_CLICK,0,0);pump(430);
            check(!keys.layoutOpen,"close button dismissed editor");
            check(both(),"first display still visible");
            check(!IsIconic(other.h),"second display restored");
            check(pixel(left,blue),"second display also visible");
        } else check(false,"start second display client");
    }
    instance.reset();
    if(prior && (GetForegroundWindow()==a.h || GetForegroundWindow()==b.h)) SetForegroundWindow(prior);
    DestroyWindow(cover);
    controller=nullptr;
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto list=screens();
    if(list.empty()) return 77;
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=proc;wc.lpszClassName=fixture;
    RegisterClassW(&wc);
    if(argc==2) {
        paint=wcscmp(argv[1],L"red")==0?red:blue;
        HWND h=CreateWindowExW(0,fixture,argv[1],WS_OVERLAPPEDWINDOW,
            list[0].work.l+50,list[0].work.t+80,540,430,nullptr,nullptr,wc.hInstance,nullptr);
        ShowWindow(h,SW_SHOWNOACTIVATE);
        SetTimer(h,2222,25000,nullptr);
        MSG m{};
        while(GetMessageW(&m,nullptr,0,0)>0) {
            if(m.message==WM_TIMER && m.wParam==2222) DestroyWindow(h);
            else DispatchMessageW(&m);
        }
        return 0;
    }
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    auto key=L"Software\\PaneFerry.Presentation."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64());
    HKEY root{};DWORD created{};
    if(RegCreateKeyExW(HKEY_CURRENT_USER,key.c_str(),0,nullptr,0,KEY_ALL_ACCESS,nullptr,&root,&created)
        !=ERROR_SUCCESS || created!=REG_CREATED_NEW_KEY) return 2;
    run(root,list);
    RegCloseKey(root);RegDeleteTreeW(HKEY_CURRENT_USER,key.c_str());CoUninitialize();
    return failures?1:0;
}
