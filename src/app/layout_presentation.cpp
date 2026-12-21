#include "app/layout_controller.h"

namespace ferry::layout {
void Controller::stopShowing() {
    KillTimer(host_,RevealTimer);
    showing_={};
}

bool Controller::showing(HWND h) const {
    return std::any_of(showing_.windows.begin(),showing_.windows.end(),[h](const MoveRequest& m) {
        return m.before.ref.h==h && m.before.ref.alive();
    });
}

void Controller::present(HMONITOR target,Ref preferred,bool activate) {
    stopShowing();
    showing_.foreground=GetForegroundWindow();
    showing_.activate=activate;
    showing_.restore=activate || (anchor_ && !panel_.dragging());

    // Explicit completion includes the other screen, even when the editor is
    // on an empty screen. Only live members on the current desktop qualify.
    auto& windows=showing_.windows;
    for(auto& screen:displays_) {
        if(!activate && screen.handle!=target) continue;
        auto it=groups_.find(screen.handle);
        if(it==groups_.end()) continue;
        auto& group=it->second;
        auto cells=zones(screen.work,group.spec);
        for(int i=0;i<int(cells.size());++i) {
            auto ref=group.members[i];
            if(!ref.alive() || !IsWindowEnabled(ref.h) || !catalog_.eligible(ref.h)) continue;
            auto before=Snapshot::read(ref.h);
            if(before.ref!=ref) continue;
            MoveRequest m{before,cells[i],group.spec.pattern==Pattern::full};
            if(!showing_.restore && IsIconic(ref.h)) continue;
            if(showing_.restore && !m.matches()) {
                auto limit=minimum(ref.h,screen.dpi);
                if(!limit || !limit->fits(m.dest)) continue;
            }
            windows.push_back(m);
        }
    }
    if(windows.empty()) return;
    auto front=std::find_if(windows.begin(),windows.end(),[&](auto& m){return m.before.ref==preferred;});
    if(front!=windows.end()) std::iter_swap(front,windows.begin());
    showMembers();
}

void Controller::showMembers() {
    auto& state=showing_;
    if(state.windows.empty()) return;
    HWND current=GetForegroundWindow();
    if(state.pass && (drag_ || panel_.dragging() || !pending_.empty() ||
       (current && current!=state.foreground && !showing(current)))) {
        stopShowing();
        return;
    }

    // Restoring another process and removing its maximized frame can be
    // asynchronous. Re-read the actual visible bounds before one correction.
    bool unsettled=false;
    for(auto& m:state.windows) {
        auto ref=m.before.ref;
        if(!ref.alive() || !catalog_.eligible(ref.h) || !IsWindowEnabled(ref.h)) {
            m.before.ref={};
            continue;
        }
        if(!state.restore || m.matches()) continue;
        unsettled=true;
        if(!state.pass) m.issue();
        else if(state.pass>=2 && !m.corrected) {
            m.corrected=true;
            if(!m.maximize && !IsIconic(ref.h) && !IsZoomed(ref.h)) position(ref.h,m.dest);
            else m.issue();
        }
    }

    // Raise every application, including windows on separate input queues.
    // A single foreground request is reserved for explicit completion.
    HWND front{};
    for(auto& m:state.windows) {
        auto ref=m.before.ref;
        if(ref.alive() && !IsIconic(ref.h)) {front=ref.h;break;}
    }
    if(front && state.activate && (!unsettled || state.pass>=2)) {
        if(current!=front) SetForegroundWindow(front);
        state.activate=false;
    }
    constexpr UINT flags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_NOSENDCHANGING;
    // Use a hidden window as an insertion point at the front of the normal
    // band. Never change an application's own always-on-top setting.
    HWND marker=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",
                                WS_POPUP,0,0,0,0,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HWND after=HWND_TOP;
    if(marker && SetWindowPos(marker,HWND_NOTOPMOST,0,0,0,0,flags) &&
       !(GetWindowLongPtrW(marker,GWL_EXSTYLE)&WS_EX_TOPMOST)) after=marker;
    for(auto& m:state.windows) {
        auto ref=m.before.ref;
        if(!ref.alive() || IsIconic(ref.h) || IsHungAppWindow(ref.h)) continue;
        if(GetWindowLongPtrW(ref.h,GWL_EXSTYLE)&WS_EX_TOPMOST) continue;
        if(SetWindowPos(ref.h,after,0,0,0,0,flags)) after=ref.h;
    }
    if(marker) DestroyWindow(marker);
    // One follow-up after the panel disappears also covers late Z-order
    // changes from a different UI thread. Never enforce order indefinitely.
    ++state.pass;
    if(!state.restore || state.pass>=5 || (state.pass>=2 && !unsettled) ||
       !SetTimer(host_,RevealTimer,80,nullptr)) stopShowing();
}
}
