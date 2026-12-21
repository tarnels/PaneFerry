#include "app/layout_controller.h"
#include <shellapi.h>

namespace ferry::layout {
void Controller::start(HWND host,std::function<void()> panelVisibilityChanged) {
    host_=host;
    panelVisibilityChanged_=std::move(panelVisibilityChanged);
    panel_.press=[this](int k){key(k);};
    panel_.assign=[this](int source,int slot){assign(source,slot);};
    panel_.resize=[this](Spec s,bool commit){change(s,commit);};
    bindings_=bindings(preferences_);
    keys_.layoutKeys=std::make_shared<const Bindings>(bindings_);
}
void Controller::settings() {
    if(configure(host_,bindings_)) keys_.layoutKeys=std::make_shared<const Bindings>(bindings_);
}
void Controller::warning(const wchar_t* reason) {
    NOTIFYICONDATAW data{sizeof(data)};
    data.hWnd=host_; data.uID=1; data.uFlags=NIF_INFO;
    data.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
    wcscpy_s(data.szInfoTitle,L"PaneFerry · 窗口布局");
    wcscpy_s(data.szInfo,reason);
    Shell_NotifyIconW(NIM_MODIFY,&data);
}
void Controller::command(Action action,HWND front) {
    if(!front || GetForegroundWindow()!=front || drag_ || !pending_.empty()) {
        if(action==Action::panel) keys_.layoutOpen=false;
        return;
    }
    if(action==Action::panel) {open(front,view_.slate);return;}
    auto h=reinterpret_cast<HWND>(catalog_.identity(front));
    move(action,h);
}
void Controller::move(Action action,HWND h) {
    if(drag_ || !pending_.empty() || !catalog_.eligible(h) || !IsWindowEnabled(h)) return;
    if(action==Action::maximize || action==Action::restore) {
        ShowWindowAsync(h,action==Action::maximize?SW_MAXIMIZE:SW_RESTORE);
        return;
    }
    displays_=screens();
    int i=screenIndex(displays_,MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST));
    if(i<0) return;
    auto& here=displays_[i];
    if(action==Action::previous || action==Action::next) {
        if(displays_.size()==1) action=action==Action::previous?Action::left:Action::right;
        else {
            int j=i+(action==Action::previous?-1:1);
            if(j<0 || j>=int(displays_.size())) return;
            auto& there=displays_[j];
            auto source=groups_.find(here.handle),target=groups_.find(there.handle);
            int from=source==groups_.end()?-1:source->second.index(h);
            bool split=from>=0 && source->second.spec.pattern>=Pattern::split;
            if(split || (target!=groups_.end() && target->second.spec.pattern>=Pattern::split)) {
                auto group=targetGroup(there,split?source->second.spec.pattern:Pattern::split);
                auto cells=zones(there.work,group.spec);
                int slot=from>=0 && from<int(cells.size())?from:0;
                auto limit=minimum(h,there.dpi);
                if(group.members[slot].alive() || (limit && !limit->fits(cells[slot]))) {
                    for(int k=0;k<int(cells.size());++k) {
                        if(group.members[k].alive()) continue;
                        slot=k;
                        if(!limit || limit->fits(cells[k])) break;
                    }
                }
                transfer(Snapshot::read(h),there,group,slot);
            } else if(auto request=layout::command(h,displays_,action)) {
                submit({*request},[this,h](bool ok){if(ok) detach(h);});
            }
            return;
        }
    }
    bool rows=action==Action::top || action==Action::bottom;
    Spec spec=preset(rows?Pattern::rows:Pattern::split);
    // Use the same rounding as the half-screen command on odd-sized work areas.
    if(rows) spec.y=double(here.work.height()/2)/here.work.height();
    else spec.x=double(here.work.width()/2)/here.work.width();
    Group group{spec};
    auto existing=groups_.find(here.handle);
    if(existing!=groups_.end() && zones(here.work,existing->second.spec)==zones(here.work,spec))
        group=existing->second;
    transfer(Snapshot::read(h),here,group,action==Action::right || action==Action::bottom?1:0);
}
Group Controller::targetGroup(const Screen& screen,Pattern fallback) {
    auto it=groups_.find(screen.handle);
    if(it!=groups_.end() && it->second.spec.pattern>=Pattern::split) return it->second;
    return Group{remembered(screen,fallback)};
}
void Controller::transfer(Snapshot source,const Screen& screen,Group group,int slot,
                          std::function<void(bool)> done) {
    HMONITOR target=screen.handle,origin{};
    int from=-1;
    Box back=source.returnBox();
    bool full=source.saved.showCmd==SW_SHOWMAXIMIZED;
    for(auto& display:displays_) {
        auto it=groups_.find(display.handle);
        if(it==groups_.end()) continue;
        int index=it->second.index(source.ref.h);
        if(index<0) continue;
        from=index;
        origin=display.handle;
        auto spec=it->second.spec;
        back=zones(display.work,spec).at(from);
        full=spec.pattern==Pattern::full;
        break;
    }
    // A same-screen Shift drag can discover an existing split at drop time.
    if(int index=group.index(source.ref.h);index>=0 && group.members[index]==source.ref) {
        origin=target;
        from=index;
        back=zones(screen.work,group.spec).at(index);
        full=group.spec.pattern==Pattern::full;
    }
    auto peer=group.members.at(slot);
    if(!peer.alive() || peer==source.ref) peer={};
    auto dest=zones(screen.work,group.spec).at(slot);
    std::vector<MoveRequest> requests{{source,dest,group.spec.pattern==Pattern::full}};
    if(peer.h) requests.push_back({Snapshot::read(peer.h),back,full});
    auto gen=generation_;
    // Keep the old membership intact until both windows accept the move.
    submit(std::move(requests),[=,this](bool ok) mutable {
        if(ok) {
            detach(source.ref.h);
            if(peer.h) detach(peer.h);
            if(origin==target) {
                if(int old=group.index(source.ref.h);old>=0) group.members[old]=peer;
            } else if(origin && peer.h) groups_.at(origin).members[from]=peer;
            group.members[slot]=source.ref;
            groups_[target]=group;
            if(gen==generation_) {
                if(origin && origin!=target && peer.h) present(origin,peer);
                present(target,source.ref);
            }
        }
        if(done) done(ok);
    });
}
void Controller::submit(std::vector<MoveRequest> requests,std::function<void(bool)> done) {
    if(!pending_.empty() || requests.empty()) {done(false);return;}
    stopShowing();
    auto list=screens();
    pending_=std::move(requests);
    done_=std::move(done);
    for(auto& m:pending_) {
        RECT r{m.dest.l,m.dest.t,m.dest.r,m.dest.b};
        int i=screenIndex(list,MonitorFromRect(&r,MONITOR_DEFAULTTONULL));
        HWND h=m.before.ref.h;
        auto min=i<0?std::nullopt:minimum(h,list[i].dpi);
        if(!m.before.ref.alive() || !catalog_.eligible(h) || !IsWindowEnabled(h) || !min || !min->fits(m.dest)) {
            finish(false);
            return;
        }
    }
    issued_=GetTickCount64();
    for(auto& m:pending_) {
        std::erase_if(recovering_,[&](auto& s){return s.ref==m.before.ref;});
        if(!m.matches() && !m.issue()) {finish(false);return;}
    }
    if(!SetTimer(host_,VerifyTimer,20,nullptr)) finish(false);
}
void Controller::timer(UINT_PTR id) {
    if(id==RevealTimer) {showMembers();return;}
    if(id==WatchTimer) {watchDrag();return;}
    if(id==DragTimer) {updateDrag(false);return;}
    if(id==RecoveryCheck) {
        KillTimer(host_,RecoveryCheck);
        for(auto& s:recovering_) if(s.ref.alive() && !closeTo(visibleBox(s.ref.h),s.box)) detach(s.ref.h);
        recovering_.clear();
        return;
    }
    if(id!=VerifyTimer || pending_.empty()) return;
    auto age=GetTickCount64()-issued_;
    bool ok=true;
    for(auto& m:pending_) {
        if(!m.before.ref.alive()) {finish(false);return;}
        if(m.matches()) continue;
        ok=false;
        if(!m.corrected && !m.maximize && age>=90 && !IsIconic(m.before.ref.h) && !IsZoomed(m.before.ref.h)) {
            m.corrected=true;
            position(m.before.ref.h,m.dest);
        }
    }
    if(ok || age>=480) finish(ok);
}
void Controller::finish(bool success,HWND interrupted) {
    KillTimer(host_,VerifyTimer);
    if(!success) {
        for(auto& m:pending_) {
            auto& s=m.before;
            if(!s.ref.alive() || s.ref.h==interrupted) {
                detach(s.ref.h);
                continue;
            }
            s.undo();
            recovering_.push_back(s);
        }
        if(!recovering_.empty()) SetTimer(host_,RecoveryCheck,350,nullptr);
        warning(L"窗口未接受新位置，已尝试恢复原布局。");
    }
    pending_.clear();
    auto callback=std::move(done_);
    if(callback) callback(success);
    if(finishAfterMove_) {
        auto request=*finishAfterMove_;
        finishAfterMove_.reset();
        if(request.foreground==GetForegroundWindow() || request.preferred.h==GetForegroundWindow())
            present(request.display,request.preferred,true);
    }
}
void Controller::reset() {
    finishAfterMove_.reset();
    close();
    if(!pending_.empty()) finish(false);
    KillTimer(host_,RecoveryCheck);
    recovering_.clear();
    KillTimer(host_,WatchTimer);
    probe_={};
    cancelDrag();
    groups_.clear();memory_.clear();deviceKeys_.clear();
}
}
