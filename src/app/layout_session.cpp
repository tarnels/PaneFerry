#include "app/layout_controller.h"
#include "windows/ratios.h"
#include <winver.h>

namespace ferry::layout {
namespace {
constexpr wchar_t viewKey[]=L"WindowGridV1";
std::wstring software(const Window& w) {
    // Keep per-window names out of the app metadata cache.
    const auto& fallback=w.app;
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,w.appProcessId());
    if(!process) return fallback;
    wchar_t path[32768]{};
    DWORD length=DWORD(std::size(path));
    bool ok=QueryFullProcessImageNameW(process,0,path,&length)!=FALSE;
    CloseHandle(process);
    if(!ok || path[0]==L'\\') return fallback;
    DWORD size=GetFileVersionInfoSizeW(path,nullptr);
    if(!size || size>4*1024*1024) return fallback;
    std::vector<BYTE> data(size);
    if(!GetFileVersionInfoW(path,0,size,data.data())) return fallback;
    struct Language {WORD lang,page;};
    Language* languages{};
    UINT bytes{};
    if(!VerQueryValueW(data.data(),L"\\VarFileInfo\\Translation",reinterpret_cast<void**>(&languages),&bytes)) return fallback;
    auto field=[&](const wchar_t* key) -> std::wstring {
        for(UINT i=0;i<bytes/sizeof(Language);++i) {
            wchar_t query[96]{};
            swprintf_s(query,L"\\StringFileInfo\\%04x%04x\\%s",languages[i].lang,languages[i].page,key);
            wchar_t* value{};
            UINT chars{};
            if(VerQueryValueW(data.data(),query,reinterpret_cast<void**>(&value),&chars) && chars>1 && *value)
                return value;
        }
        return {};
    };
    // ProductName is usually the short brand. System tools and Office
    // applications can instead report the entire OS or suite as the product.
    auto product=field(L"ProductName");
    if(!product.empty() && !product.starts_with(L"Microsoft® Windows®") &&
       !product.starts_with(L"Microsoft Windows Operating System") && product!=L"Microsoft Office")
        return product;
    auto description=field(L"FileDescription");
    return description.empty()?fallback:description;
}
std::wstring caption(HWND h) {
    wchar_t buf[256]{};
    GetWindowTextW(h,buf,256);
    return *buf?buf:L"无标题窗口";
}
}
Spec Controller::remembered(const Screen& screen,Pattern p) {
    auto key=std::make_pair(screen.handle,p);
    auto found=memory_.find(key);
    if(found!=memory_.end()) return found->second;
    if(!deviceKeys_.contains(screen.handle)) deviceKeys_[screen.handle]=displayKey(screen.device);
    Spec s=loadSpec(preferences_,deviceKeys_[screen.handle],p);
    for(auto cell:zones(screen.work,s)) if(!cell.valid()) return preset(p);
    return s;
}
void Controller::applied(const Screen& screen,const Spec& spec) {
    if(spec.pattern<Pattern::split) return;
    memory_[{screen.handle,spec.pattern}]=spec;
    auto& device=deviceKeys_[screen.handle];
    if(device.empty()) device=displayKey(screen.device);
    if(!device.empty() && !saveSpec(preferences_,device,spec))
        warning(L"比例已应用，但未能保存到该显示器。");
}
void Controller::detach(HWND h) {
    for(auto& [_,g]:groups_) if(int i=g.index(h);i>=0) g.members[i]={};
}
void Controller::event(DWORD ev,HWND h) {
    if(ev==EVENT_SYSTEM_MOVESIZESTART) {beginDrag(h);return;}
    if(ev==EVENT_SYSTEM_MOVESIZEEND) {
        if(drag_ && h==drag_->start.ref.h) updateDrag(true);
        return;
    }
    if(ev==EVENT_SYSTEM_FOREGROUND && h && h!=anchor_) {
        if(showing(h) && anchor_) anchor_=h;
        else if(anchor_ && !view_.busy) close();
    }
    if(ev!=EVENT_OBJECT_DESTROY) return;
    if(drag_) {
        if(drag_->start.ref.h==h) cancelDrag();
        else for(auto& snapshot:drag_->original) if(snapshot.ref.h==h) {cancelDrag();break;}
    }
    bool member=anchor_ && view_.existing && groups_.at(view_.screen.handle).index(h)>=0;
    detach(h);
    if(!anchor_) return;
    if(view_.busy || panel_.dragging()) return;
    if(member || std::any_of(view_.choices.begin(),view_.choices.end(),[h](const Tile& t){return t.ref.h==h;})) {
        catalog_.destroyed(h);
        listWindows();
        render();
    }
}
void Controller::open(HWND source,bool slate) {
    if(anchor_) close();
    stopShowing();
    keys_.layoutOpen=true;
    auto h=reinterpret_cast<HWND>(catalog_.identity(source));
    if(drag_ || !pending_.empty() || !h || !catalog_.eligible(h) || !IsWindowEnabled(h)) {
        keys_.layoutOpen=false;
        return;
    }
    displays_=screens();
    int i=screenIndex(displays_,MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST));
    anchor_=GetForegroundWindow();
    if(i<0 || !anchor_) {close();return;}
    source_=Ref::read(h);
    view_=View{};
    DWORD grid=1,bytes=sizeof(grid);
    if(RegGetValueW(preferences_,settingsKey,viewKey,RRF_RT_REG_DWORD,nullptr,&grid,&bytes)==ERROR_SUCCESS)
        view_.grid=grid!=0;
    view_.slate=slate;
    catalog_.refresh();
    view_.total=int(displays_.size());
    display(i);
    if(anchor_ && panelVisibilityChanged_) panelVisibilityChanged_();
}
void Controller::display(int i) {
    view_.display=i;view_.screen=displays_.at(i);
    view_.selected=0;view_.picking=false;view_.notice.clear();
    view_.limits={};
    auto it=groups_.find(view_.screen.handle);
    view_.existing=it!=groups_.end();
    view_.spec=view_.existing?it->second.spec:remembered(view_.screen,Pattern::split);
    if(view_.existing) {
        auto cells=zones(view_.screen.work,view_.spec);
        for(int j=0;j<int(cells.size());++j)
            if(!it->second.members[j].alive()) {view_.selected=j;break;}
    }
    if(view_.existing) present(view_.screen.handle,source_);
    listWindows();
    render();
}
void Controller::finishPanel() {
    FinishRequest request{view_.screen.handle,lastPlaced_.h?lastPlaced_:source_,GetForegroundWindow()};
    if(view_.busy && !pending_.empty()) {
        if(pending_.size()==1 || !view_.existing || view_.spec==groups_.at(view_.screen.handle).spec)
            request.preferred=pending_.front().before.ref;
        finishAfterMove_=request;
    }
    close();
    if(!finishAfterMove_) present(request.display,request.preferred,true);
}
void Controller::close() {
    const bool open=anchor_!=nullptr;
    stopShowing();
    cancelPreview();
    ++generation_;
    keys_.layoutOpen=false;
    panel_.hide();overlay_.hide();
    anchor_=nullptr;source_={};lastPlaced_={};view_.busy=false;
    view_.choices.clear();
    if(open && panelVisibilityChanged_) panelVisibilityChanged_();
}
void Controller::select(Pattern p) {
    if(view_.existing && view_.spec.pattern==p) return;
    view_.picking=false;
    view_.selected=0;
    change(remembered(view_.screen,p),true);
}
void Controller::render() {
    if(!anchor_) return;
    auto cells=zones(view_.screen.work,view_.spec);
    view_.occupants={};view_.blocked={};
    if(view_.existing) {
        auto& g=groups_.at(view_.screen.handle);
        for(int i=0;i<int(cells.size());++i) {
            if(!g.members[i].alive()) {view_.limits[i]={};continue;}
            auto tile=std::find_if(view_.choices.begin(),view_.choices.end(),[&](const Tile& item){return item.ref==g.members[i];});
            view_.occupants[i]=tile!=view_.choices.end()?tile->title:caption(g.members[i].h);
            if(!panel_.dragging())
                view_.limits[i]=minimum(g.members[i].h,view_.screen.dpi).value_or(Size{cells[i].width(),cells[i].height(),true});
        }
    }
    if(!view_.choices.empty()) {
        auto& tile=view_.choices.at(view_.candidate);
        source_=tile.ref;
        view_.title=tile.title;
        if(!panel_.dragging()) {
            auto limit=minimum(source_.h,view_.screen.dpi);
            for(int i=0;i<int(cells.size());++i) view_.blocked[i]=!limit || !limit->fits(cells[i]);
        }
    } else {
        source_={};
        view_.title=L"没有可用窗口";
    }
    overlay_.show(view_.screen.work,cells,view_.selected,L"",view_.blocked[view_.selected]);
    if(!panel_.show(view_)) close();
}
bool Controller::listWindows() {
    std::vector<Tile> next;
    int selected=-1,firstFree=-1;
    auto group=view_.existing?&groups_.at(view_.screen.handle):nullptr;
    for(bool local:{true,false}) for(auto& w:catalog_.windows()) {
        if(!IsWindowEnabled(w.root) || (MonitorFromWindow(w.root,MONITOR_DEFAULTTONEAREST)==view_.screen.handle)!=local) continue;
        Ref ref{w.root,w.pid,w.thread};
        if(!ref.alive()) continue;
        int slot=group?group->index(w.root):-1;
        if(slot<0 && firstFree<0) firstFree=int(next.size());
        if(ref==source_) selected=int(next.size());
        bool member=slot>=0 || std::any_of(groups_.begin(),groups_.end(),[&](auto& item){
            return item.first!=view_.screen.handle && item.second.index(w.root)>=0;
        });
        const auto& key=w.appKey.empty()?w.app:w.appKey;
        auto [name,inserted]=appNames_.try_emplace(key);
        if(inserted) name->second=software(w);
        const auto& app=name->second.empty()?w.title:name->second;
        const auto& title=w.alias.empty()?app:w.alias;
        const auto& detail=w.alias.empty()?w.title:app;
        next.push_back({ref,title,detail==title?L"":detail,w.icon,local,member,slot});
    }
    view_.candidate=selected>=0?selected:std::max(0,firstFree);
    if(view_.choices==next) return false;
    view_.choices=std::move(next);
    return true;
}
void Controller::catalogChanged() {
    if(anchor_ && !view_.busy && !panel_.dragging() && listWindows()) render();
}
void Controller::assign(int control,int slot) {
    if(!anchor_ || view_.busy || slot<0 || slot>=int(zones(view_.screen.work,view_.spec).size())) return;
    Ref window{};
    if(control>=Choice && control<Choice+pageSize) {
        int i=view_.candidate/pageSize*pageSize+control-Choice;
        if(i>=int(view_.choices.size())) return;
        window=view_.choices[i].ref;
    } else if(view_.existing && control>=Cell && control<Cell+4) {
        window=groups_.at(view_.screen.handle).members[control-Cell];
    } else return;
    view_.selected=slot;
    view_.notice.clear();
    place(window);
}
void Controller::place(Ref window) {
    auto screen=view_.screen;
    auto spec=view_.spec;
    auto cells=zones(screen.work,spec);
    int slot=view_.selected;
    auto group=view_.existing?groups_.at(screen.handle):Group{spec};
    if(!window.alive() || !catalog_.eligible(window.h) || !IsWindowEnabled(window.h)) {
        catalog_.refresh();listWindows();
        view_.notice=L"窗口已关闭或不可用，请重新选择。";
        render();return;
    }
    if(group.members[slot]==window) {
        lastPlaced_=window;
        present(screen.handle,window);
        render();return;
    }
    auto size=minimum(window.h,screen.dpi);
    if(!size || !size->fits(cells[slot])) {
        view_.notice=L"窗口尺寸受限，请放入更大的分区。";
        render();return;
    }
    view_.busy=true;
    auto gen=generation_;
    transfer(Snapshot::read(window.h),screen,group,slot,[=,this](bool ok) {
        if(ok) applied(screen,spec);
        if(gen!=generation_ || !anchor_) return;
        view_.busy=false;
        if(!ok) {view_.notice=L"无法放置或交换，请检查两个窗口的尺寸限制。";render();return;}
        view_.existing=true;
        view_.picking=false;
        lastPlaced_=source_=window;
        auto& placed=groups_.at(screen.handle);
        for(int i=0;i<int(cells.size());++i) if(!placed.members[i].alive()) {
            view_.selected=i;
            view_.picking=true;
            source_={};
            break;
        }
        listWindows();
        render();
    });
}
void Controller::cancelPreview() {
    for(auto& snapshot:preview_) {
        if(snapshot.ref.alive() && !IsIconic(snapshot.ref.h) && !IsZoomed(snapshot.ref.h)) snapshot.undo();
        snapshot={};
    }
}
void Controller::change(Spec spec,bool commit) {
    if(!anchor_ || view_.busy) return;
    if(!commit && !panel_.dragging()) {
        cancelPreview();
        view_.spec=spec;
        render();return;
    }
    if(!commit && spec==view_.spec) return;
    view_.spec=spec;
    if(!view_.existing) {render();return;}
    auto screen=view_.screen;
    auto& g=groups_.at(screen.handle);
    auto cells=zones(screen.work,spec);
    int cellCount=int(cells.size());
    if(!commit) {
        bool first=true;
        for(auto& snapshot:preview_) if(snapshot.ref.h) first=false;
        if(first) present(screen.handle,lastPlaced_);
        for(int i=0;i<cellCount;++i) {
            auto member=g.members[i];
            if(!member.alive() || IsIconic(member.h) || IsZoomed(member.h) || !IsWindowEnabled(member.h)) continue;
            auto& before=preview_[i];
            if(!before.ref.h && catalog_.eligible(member.h)) before=Snapshot::read(member.h);
            if(before.ref==member && view_.limits[i].fits(cells[i])) position(member.h,cells[i]);
        }
        render();return;
    }
    // Keep slot identities on a template change. If a slot disappears, use
    // an empty one first and leave any excess windows where they were.
    Group next{spec,g.members};
    for(int i=cellCount;i<int(next.members.size());++i) {
        auto displaced=next.members[i];
        next.members[i]={};
        if(!displaced.alive()) continue;
        for(int j=0;j<cellCount;++j) if(!next.members[j].alive()) {
            next.members[j]=displaced;break;
        }
    }
    std::vector<MoveRequest> requests;
    for(int i=0;i<cellCount;++i) {
        Ref member=next.members[i];
        if(!member.alive()) continue;
        auto before=preview_[i].ref==member?preview_[i]:Snapshot::read(member.h);
        requests.push_back({before,cells[i],spec.pattern==Pattern::full});
    }
    preview_={};
    if(requests.empty()) {g=next;applied(screen,spec);render();return;}
    auto gen=generation_;
    auto preferred=lastPlaced_.h?lastPlaced_:source_;
    view_.busy=true;
    submit(std::move(requests),[=,this](bool ok) {
        if(ok) {
            groups_.at(screen.handle)=next;
            applied(screen,spec);
            if(gen==generation_) present(screen.handle,preferred);
        }
        if(gen!=generation_) return;
        view_.busy=false;view_.spec=groups_.at(screen.handle).spec;
        if(!ok) view_.notice=L"大小受限，保留上次布局。";
        listWindows();
        render();
    });
}
void Controller::key(int k) {
    if(!anchor_) return;
    if(k==0) {close();return;}
    if(k==VK_ESCAPE) {finishPanel();return;}
    if(view_.busy || panel_.dragging()) return;
    view_.notice.clear();
    if(k==GridView || k==ListView) {
        view_.grid=k==GridView;
        DWORD grid=view_.grid;
        if(RegSetKeyValueW(preferences_,settingsKey,viewKey,REG_DWORD,&grid,sizeof(grid))!=ERROR_SUCCESS)
            view_.notice=L"本次已切换视图，未能保存偏好。";
        render();return;
    }
    if(k==VK_TAB) {if(view_.total>1) display((view_.display+1)%view_.total);return;}
    if(k>='1' && k<='8') {select(Pattern(k-'1'));return;}
    if(k==VK_BACK) {
        if(view_.picking) {view_.picking=false;render();}
        else display(view_.display);
        return;
    }
    int dx=(k==VK_RIGHT)-(k==VK_LEFT),dy=(k==VK_DOWN)-(k==VK_UP);
    auto cells=zones(view_.screen.work,view_.spec);
    if(k>=Cell && k<Cell+int(cells.size())) {view_.selected=k-Cell;k=VK_RETURN;}
    if(k==VK_RETURN) {
        if(!view_.choices.empty()) place(view_.choices[view_.candidate].ref);
        return;
    }
    if((k>=Choice && k<Choice+pageSize) || k==PrevPage || k==NextPage || (view_.picking && (dy || (dx && view_.grid)))) {
        if(view_.choices.empty()) return;
        int i=view_.candidate;
        if(k>=Choice && k<Choice+pageSize) i=i/pageSize*pageSize+k-Choice;
        else i+=k==PrevPage?-pageSize:k==NextPage?pageSize:view_.grid?dx+dy*2:dy;
        view_.candidate=std::clamp(i,0,int(view_.choices.size())-1);
        view_.picking=true;
        render();return;
    }
    if(dx || dy) {
        view_.picking=false;
        view_.selected=adjacent(cells,view_.selected,dx,dy);
    }
    auto spec=view_.spec;
    if(k=='M' && (spec.pattern==Pattern::wide || spec.pattern==Pattern::mainSide)) {
        spec.mirror=!spec.mirror;change(spec,true);return;
    }
    if(k=='R') {change(preset(spec.pattern),true);return;}
    render();
}
}
