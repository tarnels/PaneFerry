#include "windows/placement.h"
#include <cstdio>
using namespace ferry::layout;
namespace {
bool refuse{},delay{};
int failures{};
void check(bool ok,const char* what) {
    std::printf("%s %s\n",ok?"PASS":"FAIL",what);
    failures+=!ok;
}
LRESULT CALLBACK fixture(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_GETMINMAXINFO) {
        if(delay) Sleep(90);
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={360,225};
        return 0;
    }
    if(msg==WM_WINDOWPOSCHANGING && refuse)
        reinterpret_cast<WINDOWPOS*>(l)->flags|=SWP_NOMOVE|SWP_NOSIZE;
    return DefWindowProcW(h,msg,w,l);
}
void pump(int ms=100) {
    auto start=GetTickCount64();
    do {
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&m);
        Sleep(5);
    } while(GetTickCount64()-start<ULONGLONG(ms));
}
}
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto list=screens();
    if(list.empty()) return 77;
    for(auto& s:list) std::printf("screen %d,%d %dx%d at %u dpi\n",s.work.l,s.work.t,s.work.width(),s.work.height(),s.dpi);
    WNDCLASSW c{};
    c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"PaneFerry.PlacementTest"; c.lpfnWndProc=fixture;
    RegisterClassW(&c);
    HWND h=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,c.lpszClassName,L"PaneFerry layout test",WS_OVERLAPPEDWINDOW,
        list[0].work.l+60,80,480,300,nullptr,nullptr,c.hInstance,nullptr);
    if(!h) return 2;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    pump();
    auto initial=Snapshot::read(h);
    auto min=minimum(h,list[0].dpi);
    check(min && min->w>300 && !min->fits({0,0,200,300}),"minimum bounds");
    auto move=[&](Action a) {
        auto request=command(h,list,a);
        if(!request || !request->issue()) return false;
        pump();
        if(!request->matches() && !request->maximize) {position(h,request->dest);pump();}
        auto b=visibleBox(h);
        std::printf("got %d,%d,%d,%d target %d,%d,%d,%d\n",b.l,b.t,b.r,b.b,request->dest.l,request->dest.t,request->dest.r,request->dest.b);
        return request->matches();
    };
    check(move(Action::left),"half work area");
    if(list.size()>1) {
        check(!command(h,list,Action::previous),"outer boundary");
        check(move(Action::next),"next display");
        check(move(Action::previous),"previous display");
        ShowWindow(h,SW_MAXIMIZE); pump();
        check(move(Action::next),"maximized cross display");
        ShowWindow(h,SW_RESTORE); pump();
        check(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST)==list[1].handle,"restore on destination");
    } else std::puts("SKIP physical dual display");
    refuse=true;
    auto denied=command(h,list,Action::right);
    if(denied) denied->issue();
    pump();
    check(denied && !denied->matches(),"detect refused move");
    refuse=false;
    initial.undo();pump();
    check(closeTo(initial.box,visibleBox(h)),"restore snapshot");
    DestroyWindow(h);
    check(!initial.ref.alive(),"destroyed identity invalidated");
    return failures?1:0;
}
