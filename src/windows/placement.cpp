#include "windows/placement.h"
#include <dwmapi.h>
#include <shellscalingapi.h>

namespace ferry::layout {
namespace {
Box box(RECT r) {return {r.left,r.top,r.right,r.bottom};}
Box outer(HWND h) {RECT r{}; GetWindowRect(h,&r); return box(r);}
Box frame(HWND h) {
    if(IsZoomed(h) || IsIconic(h)) {
        RECT r{};
        AdjustWindowRectExForDpi(&r,DWORD(GetWindowLongPtrW(h,GWL_STYLE))&~(WS_MAXIMIZE|WS_MINIMIZE),
                                 FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)),GetDpiForWindow(h));
        return {-r.left,0,r.right,r.bottom};
    }
    auto o=outer(h),v=visibleBox(h);
    return {v.l-o.l,v.t-o.t,o.r-v.r,o.b-v.b};
}
BOOL CALLBACK collect(HMONITOR monitor,HDC,LPRECT,LPARAM data) {
    MONITORINFOEXW m{};
    m.cbSize=sizeof(m);
    if(GetMonitorInfoW(monitor,&m)) {
        UINT dpi=96,y=96;
        GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&dpi,&y);
        reinterpret_cast<std::vector<Screen>*>(data)->push_back({monitor,box(m.rcMonitor),box(m.rcWork),m.szDevice,dpi});
    }
    return TRUE;
}
}
std::vector<Screen> screens() {
    std::vector<Screen> result;
    EnumDisplayMonitors(nullptr,nullptr,collect,reinterpret_cast<LPARAM>(&result));
    bool stacked=result.size()==2 && vertical(result.front().bounds,result.back().bounds);
    std::sort(result.begin(),result.end(),[stacked](const Screen& a,const Screen& b) {
        if(!stacked && a.bounds.l!=b.bounds.l) return a.bounds.l<b.bounds.l;
        return a.bounds.t<b.bounds.t;
    });
    return result;
}
int screenIndex(const std::vector<Screen>& list,HMONITOR monitor) {
    for(int i=0;i<int(list.size());++i) if(list[i].handle==monitor) return i;
    return -1;
}
Box visibleBox(HWND h) {
    RECT r{};
    if(!IsIconic(h) && SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r))) && box(r).valid())
        return box(r);
    return outer(h);
}
Ref Ref::read(HWND h) {
    Ref result{h};
    result.thread=GetWindowThreadProcessId(h,&result.pid);
    return result;
}
bool Ref::alive() const {return h && thread && read(h)==*this;}
Snapshot Snapshot::read(HWND h) {
    Snapshot result{Ref::read(h),visibleBox(h)};
    result.saved.length=sizeof(WINDOWPLACEMENT);
    if(!GetWindowPlacement(h,&result.saved)) result.ref={};
    return result;
}
Box Snapshot::returnBox() const {
    // Iconic windows report a parked rectangle off the virtual desktop.
    // A displaced peer should inherit the normal placement instead.
    if(saved.showCmd!=SW_SHOWMINIMIZED) return box;
    MONITORINFO monitor{sizeof(monitor)};
    if(!GetMonitorInfoW(MonitorFromWindow(ref.h,MONITOR_DEFAULTTONEAREST),&monitor)) return {};
    auto r=saved.rcNormalPosition;
    OffsetRect(&r,monitor.rcWork.left-monitor.rcMonitor.left,monitor.rcWork.top-monitor.rcMonitor.top);
    auto f=frame(ref.h);
    return {r.left+f.l,r.top+f.t,r.right-f.r,r.bottom-f.b};
}
void Snapshot::undo() const {
    if(!ref.alive()) return;
    auto wp=saved;
    wp.flags|=WPF_ASYNCWINDOWPLACEMENT;
    if(wp.showCmd==SW_SHOWNORMAL) wp.showCmd=SW_SHOWNOACTIVATE;
    SetWindowPlacement(ref.h,&wp);
}
std::optional<Size> minimum(HWND h,UINT dpi) {
    UINT current=GetDpiForWindow(h);
    if(!current || !dpi) return {};
    MINMAXINFO info{};
    info.ptMinTrackSize={GetSystemMetricsForDpi(SM_CXMINTRACK,current),GetSystemMetricsForDpi(SM_CYMINTRACK,current)};
    DWORD_PTR result{};
    if(!SendMessageTimeoutW(h,WM_GETMINMAXINFO,0,reinterpret_cast<LPARAM>(&info),
                            SMTO_ABORTIFHUNG|SMTO_BLOCK|SMTO_ERRORONEXIT,45,&result)) return {};
    auto f=frame(h);
    int w=info.ptMinTrackSize.x-f.l-f.r,ht=info.ptMinTrackSize.y-f.t-f.b;
    const bool fixed=!(GetWindowLongPtrW(h,GWL_STYLE)&WS_THICKFRAME) && !IsIconic(h) && !IsZoomed(h);
    if(fixed) {
        auto v=visibleBox(h);
        w=v.width(); ht=v.height();
    }
    return Size{std::max(1,MulDiv(w,dpi,current)),std::max(1,MulDiv(ht,dpi,current)),fixed};
}
bool position(HWND h,Box dest) {
    if(!dest.valid()) return false;
    auto f=frame(h);
    return SetWindowPos(h,nullptr,dest.l-f.l,dest.t-f.t,dest.width()+f.l+f.r,dest.height()+f.t+f.b,
                        SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_ASYNCWINDOWPOS)!=FALSE;
}
bool MoveRequest::issue() const {
    HWND h=before.ref.h;
    if(!before.ref.alive() || !dest.valid()) return false;
    if(maximize) {
        RECT target{dest.l,dest.t,dest.r,dest.b};
        HMONITOR to=MonitorFromRect(&target,MONITOR_DEFAULTTONEAREST);
        auto wp=before.saved;
        // The restore rectangle is an outer frame in workspace coordinates.
        // Map it once, without adding the invisible border a second time.
        MONITORINFO from{sizeof(from)},next{sizeof(next)};
        if(!GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&from) || !GetMonitorInfoW(to,&next)) return false;
        auto old=wp.rcNormalPosition;
        bool tool=(GetWindowLongPtrW(h,GWL_EXSTYLE)&WS_EX_TOOLWINDOW)!=0;
        if(!tool) OffsetRect(&old,from.rcWork.left-from.rcMonitor.left,from.rcWork.top-from.rcMonitor.top);
        auto normal=remap(box(old),box(from.rcWork),box(next.rcWork));
        wp.rcNormalPosition={normal.l,normal.t,normal.r,normal.b};
        if(!tool) OffsetRect(&wp.rcNormalPosition,next.rcMonitor.left-next.rcWork.left,next.rcMonitor.top-next.rcWork.top);
        wp.flags=WPF_ASYNCWINDOWPLACEMENT;
        wp.showCmd=SW_SHOWNOACTIVATE;
        if(!SetWindowPlacement(h,&wp)) return false;
        return ShowWindowAsync(h,SW_MAXIMIZE)!=FALSE;
    }
    if(IsIconic(h) || IsZoomed(h)) {
        // Queue the restore before positioning, even for a window on this thread.
        auto wp=before.saved;
        wp.flags=WPF_ASYNCWINDOWPLACEMENT;
        wp.showCmd=SW_SHOWNOACTIVATE;
        if(!SetWindowPlacement(h,&wp)) return false;
    }
    return position(h,dest);
}
bool MoveRequest::matches() const {
    HWND h=before.ref.h;
    if(!before.ref.alive() || IsIconic(h)) return false;
    if(maximize) {
        RECT r{dest.l,dest.t,dest.r,dest.b};
        return IsZoomed(h) && MonitorFromWindow(h,MONITOR_DEFAULTTONULL)==MonitorFromRect(&r,MONITOR_DEFAULTTONULL);
    }
    return !IsZoomed(h) && closeTo(visibleBox(h),dest);
}
std::optional<MoveRequest> command(HWND h,const std::vector<Screen>& displays,Action action) {
    int i=screenIndex(displays,MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST));
    if(i<0) return {};
    auto s=Snapshot::read(h);
    auto& from=displays[i];
    if(action==Action::previous || action==Action::next) {
        if(displays.size()==1) action=action==Action::previous?Action::left:Action::right;
        else {
            int j=i+(action==Action::previous?-1:1);
            if(j<0 || j>=int(displays.size())) return {};
            if(IsZoomed(h)) return MoveRequest{s,displays[j].work,true};
            return MoveRequest{s,remap(s.box,from.work,displays[j].work)};
        }
    }
    auto dest=half(from.work,action);
    if(!dest.valid()) return {};
    return MoveRequest{s,dest};
}
}
