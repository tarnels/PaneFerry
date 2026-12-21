#include "windows/placement.h"
#include <cstdio>
using namespace ferry::layout;
namespace {
constexpr UINT Delay=WM_APP+1, Refuse=WM_APP+2;
constexpr wchar_t fixtureName[]=L"PaneFerry.Layout.RemoteFixture";
LRESULT CALLBACK fixture(HWND h,UINT msg,WPARAM w,LPARAM l) {
    static bool refuse=false,slow=false;
    switch(msg) {
    case Delay:slow=w!=0;return 0;
    case Refuse:refuse=w!=0;return 0;
    case WM_GETMINMAXINFO:
        if(slow) Sleep(300);
        reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={460,350};
        return 0;
    case WM_WINDOWPOSCHANGING:
        if(refuse) reinterpret_cast<WINDOWPOS*>(l)->flags|=SWP_NOMOVE|SWP_NOSIZE;
        break;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
int child(const Screen& screen) {
    WNDCLASSW wc{};
    wc.lpfnWndProc=fixture;wc.lpszClassName=fixtureName;wc.hInstance=GetModuleHandleW(nullptr);
    RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,fixtureName,L"PaneFerry external placement test",WS_OVERLAPPEDWINDOW,
        screen.work.l+50,screen.work.t+50,650,410,nullptr,nullptr,wc.hInstance,nullptr);
    if(!h) return 2;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    constexpr UINT_PTR deadline=0x5046;
    SetTimer(h,deadline,15000,nullptr);
    MSG m{};
    while(GetMessageW(&m,nullptr,0,0)>0) {
        if(m.hwnd==h && m.message==WM_TIMER && m.wParam==deadline) DestroyWindow(h);
        else DispatchMessageW(&m);
    }
    return 0;
}
int errors{};
void check(bool ok,const char* action) {
    std::printf("%s %s\n",ok?"PASS":"FAIL",action);
    if(!ok) ++errors;
}
void verify(HWND h,const std::vector<Screen>& list) {
    Sleep(320);
    auto initial=Snapshot::read(h);
    auto log=[&](const char* step) {
        auto s=Snapshot::read(h);auto p=s.saved.rcNormalPosition;
        std::printf("%s zoomed=%d iconic=%d box %d,%d,%d,%d restore %ld,%ld,%ld,%ld\n",
                    step,IsZoomed(h),IsIconic(h),s.box.l,s.box.t,s.box.r,s.box.b,p.left,p.top,p.right,p.bottom);
    };
    log("initial");
    auto limit=minimum(h,list[0].dpi);
    check(limit && limit->w>=400 && limit->h>=300,"cross-process minimum size");
    SendMessageW(h,Delay,TRUE,0);
    auto start=GetTickCount64();
    auto delayed=minimum(h,list[0].dpi);
    check(!delayed && GetTickCount64()-start<230,"bounded probe of stalled app");
    Sleep(340);SendMessageW(h,Delay,FALSE,0);
    auto apply=[&](Action action) {
        auto m=command(h,list,action);
        if(!m || !m->issue()) return false;
        for(int i=0;i<30;++i) {
            Sleep(20);
            if(m->matches()) return true;
            if(i==5 && !m->maximize) position(h,m->dest);
        }
        return false;
    };
    check(apply(Action::left),"external window snapped");
    if(list.size()>1) {
        check(apply(Action::next),"move external window between displays");
        log("pre-max");
        ShowWindowAsync(h,SW_MAXIMIZE);Sleep(350);
        log("post-max");
        check(IsZoomed(h) && apply(Action::previous),"move maximized external window");
        log("post-move");
        ShowWindowAsync(h,SW_RESTORE);Sleep(350);
        log("post-restore");
        check(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST)==list.front().handle,"external restore on destination");
        if(list[0].dpi==list[1].dpi && list[0].work.width()==list[1].work.width() && list[0].work.height()==list[1].work.height())
            check(closeTo(visibleBox(h),half(list.front().work,Action::left)),"no frame drift after maximize and restore");
    }
    SendMessageW(h,Refuse,TRUE,0);
    check(!apply(Action::right) && initial.ref.alive(),"refused position detected");
    SendMessageW(h,Refuse,FALSE,0);
    initial.undo();Sleep(280);log("undone");
    check(closeTo(visibleBox(h),initial.box),"restore original placement");
}
}
int wmain(int argc,wchar_t**) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto list=screens();
    if(list.empty()) return 77;
    if(argc==2) return child(list.front());
    wchar_t path[32768]{};
    GetModuleFileNameW(nullptr,path,32768);
    std::wstring commandLine=L"\""+std::wstring(path)+L"\" --child";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION info{};
    if(!CreateProcessW(path,commandLine.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&info)) return 2;
    HWND h=nullptr;
    for(int i=0;i<100 && !h;++i) {
        Sleep(20);
        while((h=FindWindowExW(nullptr,h,fixtureName,nullptr))) {
            DWORD pid{};
            GetWindowThreadProcessId(h,&pid);
            if(pid==info.dwProcessId && IsWindowVisible(h)) break;
        }
    }
    check(h!=nullptr,"controlled application ready");
    if(h) {verify(h,list);PostMessageW(h,WM_CLOSE,0,0);}
    check(WaitForSingleObject(info.hProcess,3000)==WAIT_OBJECT_0,"controlled app closed");
    CloseHandle(info.hThread);CloseHandle(info.hProcess);
    return errors?1:0;
}
