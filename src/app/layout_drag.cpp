#include "app/layout_controller.h"

namespace ferry::layout {
namespace {
bool held(int vk) {return vk && (GetAsyncKeyState(vk)&0x8000);}
bool buttonDown() {return held(GetSystemMetrics(SM_SWAPBUTTON)?VK_RBUTTON:VK_LBUTTON);}
void restoreNeighbours(Drag& d) {
    for(int i=0;i<int(d.sent.size());++i) {
        if(!d.sent[i].valid()) continue;
        auto& before=d.original[i];
        if(before.ref.alive() && !IsIconic(before.ref.h) && !IsZoomed(before.ref.h)) before.undo();
        d.sent[i]={};
    }
}
}
bool Controller::snapHeld() const {return held(bindings_.back());}
void Controller::armDrag() {
    if(bindings_.back() && !anchor_ && !drag_) SetTimer(host_,WatchTimer,20,nullptr);
}
void Controller::watchDrag() {
    // Some custom title bars move the top-level window directly without
    // generating EVENT_SYSTEM_MOVESIZESTART. Observe only while the key is held.
    if(!snapHeld() || drag_ || anchor_) {
        KillTimer(host_,WatchTimer);
        probe_={};
        return;
    }
    if(!buttonDown() || !pending_.empty()) {probe_={};return;}
    POINT pt{};
    if(!GetCursorPos(&pt)) return;
    HWND h=GetForegroundWindow();
    if(!probe_.ref.alive() || probe_.ref.h!=h) {
        probe_={};
        if(h && GetAncestor(WindowFromPoint(pt),GA_ROOT)==h && catalog_.eligible(h)) {
            probe_=Snapshot::read(h);
            probePoint_=pt;
        }
        return;
    }
    // Ignore text selection, in-app dragging and resizing. The window itself
    // must translate with the pointer, retaining the same dimensions.
    auto box=visibleBox(h),old=probe_.box;
    auto dx=box.l-old.l,dy=box.t-old.t;
    if((std::abs(dx)<4 && std::abs(dy)<4) || std::abs(box.width()-old.width())>1 ||
       std::abs(box.height()-old.height())>1 || std::abs(dx-(pt.x-probePoint_.x))>32 ||
       std::abs(dy-(pt.y-probePoint_.y))>32) return;
    auto before=probe_;
    beginDrag(h);
    if(drag_) {
        drag_->customMove=true;
        drag_->moved=true;
        drag_->start=before;
        updateDrag(false);
    }
}
void Controller::beginDrag(HWND h) {
    if(!h) return;
    stopShowing();
    if(drag_ && drag_->customMove && drag_->start.ref.h==h) {drag_->customMove=false;return;}
    if(std::any_of(pending_.begin(),pending_.end(),[h](const auto& m){return m.before.ref.h==h;})) {
        // A second drag can beat the verification timer of the first swap.
        bool placed=std::all_of(pending_.begin(),pending_.end(),[](const auto& m){return m.matches();});
        finish(placed,h);
    }
    std::erase_if(recovering_,[h](auto& s){return s.ref.h==h;});
    if(!pending_.empty() || !catalog_.eligible(h) || !IsWindowEnabled(h)) return;
    KillTimer(host_,WatchTimer);
    auto buttonStart=probe_;
    probe_={};
    cancelDrag();
    if(anchor_) close();
    Drag d;
    d.started=GetTickCount();
    // MOVESIZESTART is delivered out of context. The first mouse delta
    // may already have been applied by the time the event reaches us.
    d.start=buttonStart.ref.h==h && buttonStart.ref.alive()?buttonStart:Snapshot::read(h);
    if(!d.start.ref.alive()) return;
    displays_=screens();
    for(auto& screen:displays_) {
        auto group=groups_.find(screen.handle);
        if(group==groups_.end()) continue;
        auto& g=group->second;
        int index=g.index(h);
        if(index<0) continue;
        d.screen=screen;
        d.slot=index;
        d.latest=g.spec;
        auto cells=zones(screen.work,g.spec);
        for(int i=0;i<int(cells.size());++i) {
            auto member=g.members[i];
            if(!member.alive() || IsIconic(member.h) || IsZoomed(member.h)) continue;
            d.original[i]=Snapshot::read(member.h);
            d.limits[i]=minimum(member.h,screen.dpi).value_or(Size{cells[i].width(),cells[i].height()});
        }
        break;
    }
    drag_=d;
    if(!SetTimer(host_,DragTimer,16,nullptr)) drag_.reset();
}
void Controller::mouseUp(POINT pt,bool snap) {
    if(!drag_ || drag_->released) return;
    auto& d=*drag_;
    d.released=true;
    d.releaseTime=GetTickCount();
    d.releasePoint=pt;
    d.snapAtRelease=snap;
}
void Controller::updateDrag(bool end) {
    if(!drag_) return;
    POINT pt{};GetCursorPos(&pt);
    auto escape=keys_.lastEscape.load();
    if(escape && LONG(escape-drag_->started)>=0) {cancelDrag();return;}
    // A crashed or hung application can omit MOVESIZEEND.
    if(drag_->released) sampleDrag(drag_->releasePoint,drag_->snapAtRelease,
                                   end || drag_->customMove || GetTickCount()-drag_->releaseTime>350);
    else sampleDrag(pt,snapHeld(),end || (drag_->customMove && !buttonDown()));
}
void Controller::cancelDrag() {
    if(!drag_) return;
    KillTimer(host_,DragTimer);
    restoreNeighbours(*drag_);
    overlay_.hide();
    drag_.reset();
}
void Controller::sampleDrag(POINT pt,bool absorb,bool end) {
    if(!drag_) return;
    auto& d=*drag_;
    if(!d.start.ref.alive()) {cancelDrag();return;}
    Box now=visibleBox(d.start.ref.h);
    auto old=d.start.box;
    // Track only the user-dragged HWND. Changes we make to its neighbours
    // cannot produce a second resize session.
    if(!closeTo(old,now) && std::abs(now.width()-old.width())<=1 && std::abs(now.height()-old.height())<=1)
        d.moved=true;
    if(absorb && !d.resizing) d.moved=true;
    if(!d.moved && d.slot>=0 && d.original[d.slot].ref.h && !IsZoomed(d.start.ref.h)) {
        bool x=std::abs(now.width()-old.width())>1 && (std::abs(now.l-old.l)<=1 || std::abs(now.r-old.r)<=1);
        bool y=std::abs(now.height()-old.height())>1 && (std::abs(now.t-old.t)<=1 || std::abs(now.b-old.b)<=1);
        if(x || y) d.resizing=true;
    }
    if(d.resizing) resizeDrag(d,now,end);
    else moveDrag(d,pt,absorb,end);
    if(end) {
        KillTimer(host_,DragTimer);
        overlay_.hide();
        drag_.reset();
        if(snapHeld()) armDrag();
    }
}
void Controller::resizeDrag(Drag& d,Box current,bool end) {
    auto& group=groups_.at(d.screen.handle);
    auto area=d.screen.work;
    auto spec=group.spec;
    auto original=zones(area,spec);
    auto start=original.at(d.slot);
    auto changed=[](int a,int b){return std::abs(a-b)>1;};
    bool left=changed(current.l,start.l),right=changed(current.r,start.r);
    bool top=changed(current.t,start.t),bottom=changed(current.b,start.b);
    int edges=int(left)+int(right)+int(top)+int(bottom);
    if(!edges) {
        restoreNeighbours(d);
        return;
    }

    // Only a single shared edge belongs to the layout. An outer edge or
    // corner gives control back to Windows for the remainder of the gesture.
    bool shared=false;
    if(!d.freeResize && edges==1) {
        int before=left?start.l:right?start.r:top?start.t:start.b;
        int after=left?current.l:right?current.r:top?current.t:current.b;
        for(auto line:dividers(area,group.spec,d.limits)) {
            if((line.axis==1)!=(top || bottom) || line.value!=before) continue;
            shared=adjust(spec,area,line,after);
            break;
        }
    }
    if(!shared) {
        d.freeResize=true;
        restoreNeighbours(d);
        if(end) detach(d.start.ref.h);
        return;
    }
    auto cells=zones(area,spec);
    std::vector<MoveRequest> changes;
    for(int i=0;i<int(cells.size());++i) {
        auto& s=d.original[i];
        if(!s.ref.alive() || IsIconic(s.ref.h) || IsZoomed(s.ref.h)) continue;
        if(end) {
            if(i==d.slot || cells[i]!=original[i] || d.sent[i].valid()) changes.push_back({s,cells[i]});
            continue;
        }
        // Windows owns the sizing HWND until MOVESIZEEND. Writing it back
        // here would alternate between our constrained box and the pointer.
        if(i==d.slot || d.sent[i]==cells[i] || (cells[i]==original[i] && !d.sent[i].valid())) continue;
        if(position(s.ref.h,cells[i])) d.sent[i]=cells[i];
    }
    if(!end) return;
    auto screen=d.screen;
    submit(std::move(changes),[this,screen,spec](bool ok){
        if(!ok) return;
        groups_.at(screen.handle).spec=spec;
        applied(screen,spec);
    });
}
void Controller::moveDrag(Drag& d,POINT pt,bool absorb,bool end) {
    HMONITOR monitor=MonitorFromPoint(pt,MONITOR_DEFAULTTONULL);
    auto it=groups_.find(monitor);
    int i=screenIndex(displays_,monitor);
    auto ordinary=[&] {
        if(d.preview) overlay_.hide();
        d.preview=false;
        if(end && !closeTo(d.start.box,visibleBox(d.start.ref.h))) detach(d.start.ref.h);
    };
    if(!absorb || i<0) {ordinary();return;}
    auto& screen=displays_[i];
    auto aligned=[&](Box dest,const Group& group) -> Ref {
        for(auto& w:catalog_.windows()) {
            if(w.root==d.start.ref.h || group.index(w.root)>=0 || IsIconic(w.root) || IsZoomed(w.root) ||
               !IsWindowEnabled(w.root) || MonitorFromWindow(w.root,MONITOR_DEFAULTTONULL)!=monitor) continue;
            Ref candidate{w.root,w.pid,w.thread};
            if(candidate.alive() && closeTo(visibleBox(w.root),dest,2) && catalog_.eligible(w.root)) return candidate;
        }
        return {};
    };
    if(!d.preview || d.over!=monitor) {
        auto pattern=d.slot>=0 && d.latest.pattern>=Pattern::split?d.latest.pattern:Pattern::split;
        d.destination=it!=groups_.end()?it->second:targetGroup(screen,pattern);
        // Existing 1:1 halves take precedence over a saved, but inactive,
        // ratio. Require the opposite window to match the exact other half.
        if(it==groups_.end() && d.slot<0) {
            Group pair{preset(Pattern::split)};
            auto halves=zones(screen.work,pair.spec);
            for(int k=0;k<2;++k) {
                if(!shiftedHalf(d.start.box,halves[k])) continue;
                auto other=aligned(halves[1-k],pair);
                if(!other.h) continue;
                pair.members[k]=d.start.ref;
                pair.members[1-k]=other;
                d.destination=pair;
                break;
            }
        }
    }
    auto& group=d.destination;
    auto cells=zones(screen.work,group.spec);
    int slot=hit(cells,pt.x,pt.y);
    if(slot<0) {ordinary();return;}

    // A visually split pair can predate the session. Resolve BOTH ends from
    // the starting rectangle, even if only one slot was known to PaneFerry.
    if(!d.preview || d.over!=monitor || d.target!=slot) {
        if(it!=groups_.end()) group=it->second;
        if(d.slot<0 && cells.size()>1) {
            for(int k=0;k<int(cells.size());++k)
                if(!group.members[k].alive() && closeTo(d.start.box,cells[k],2)) group.members[k]=d.start.ref;
        }
        if(!group.members[slot].alive() && (it==groups_.end() || group.index(d.start.ref.h)>=0))
            group.members[slot]=aligned(cells[slot],group);
        if(d.slot<0 && cells.size()==2 && group.members[slot].alive() && !group.members[1-slot].alive() &&
           group.members[slot]!=d.start.ref && shiftedHalf(d.start.box,cells[1-slot]))
            group.members[1-slot]=d.start.ref;
    }
    Ref peer=group.members[slot];
    if(!peer.alive()) peer={};
    // Never turn an advertised swap into a different operation on mouse up.
    if(end && d.preview && d.target==slot && d.over==monitor && d.peer!=peer) {
        d.start.undo();
        return;
    }
    if(!end && d.preview && d.target==slot && d.over==monitor && d.peer==peer) return;
    d.preview=true; d.target=slot; d.over=monitor; d.peer=peer;
    int local=group.index(d.start.ref.h);
    Box back=local>=0?cells[local]:d.start.returnBox();
    if(d.slot>=0) back=zones(d.screen.work,groups_.at(d.screen.handle).spec).at(d.slot);
    auto sourceMin=minimum(d.start.ref.h,screen.dpi);
    RECT old{back.l,back.t,back.r,back.b};
    int j=screenIndex(displays_,MonitorFromRect(&old,MONITOR_DEFAULTTONEAREST));
    auto peerMin=peer.h && j>=0?minimum(peer.h,displays_[j].dpi):std::optional<Size>{Size{}};
    d.drop=sourceMin && peerMin?dropAction(d.slot>=0 || local>=0,peer==d.start.ref,peer.h!=nullptr,
                    cells[slot],back,*sourceMin,*peerMin):Drop::blocked;
    if(!end) {
        auto text=d.drop==Drop::join?L"加入":d.drop==Drop::swap?L"交换":d.drop==Drop::replace?L"替换":
            d.drop==Drop::blocked?L"尺寸不足，无法放置":L"保持原位";
        overlay_.show(screen.work,cells,slot,text,d.drop==Drop::blocked);
        return;
    }
    if(d.drop==Drop::none || d.drop==Drop::blocked) {d.start.undo();return;}
    transfer(d.start,screen,group,slot);
}
}
