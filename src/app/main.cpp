#include "input/keyboard.h"
#include "app/preferences.h"
#include "app/about.h"
#include "app/layout_controller.h"
#include "ui/panel.h"
#include "../../resources/window_alias.h"
#include <shellapi.h>
#include <windowsx.h>
#include <wtsapi32.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>

namespace ferry {
namespace {
struct BinderTrace {
    FILE* file{};
    BinderTrace() {
        wchar_t path[MAX_PATH]{};
        auto len=GetEnvironmentVariableW(L"PANEFERRY_BENCH_TRACE",path,MAX_PATH);
        if(len>0 && len<MAX_PATH) _wfopen_s(&file,path,L"wt");
    }
    ~BinderTrace(){ if(file) fclose(file); }
    void point(const char* action,HWND a=nullptr, HWND b=nullptr) {
        if(file) { std::fprintf(file,"%lu %s %p %p\n",GetTickCount(),action,static_cast<void*>(a),static_cast<void*>(b)); std::fflush(file); }
    }
};
constexpr UINT TrayMessage=WM_APP+10;
constexpr UINT_PTR CatalogTimer=1, ShowTimer=2, FrameTimer=3, RecoveryTimer=4;
constexpr UINT RecoveryDelay=5000;
constexpr DWORD HoldDelay=60; // Above the 35 ms quick-gesture fixture, rechecked against grid/preview latency.
struct AliasEdit {
    const Window& window;
    HWND& handle;
    std::wstring result;

    static INT_PTR CALLBACK dialogProc(HWND dialog,UINT message,WPARAM w,LPARAM l) {
        constexpr int MaxAliasLength=80;
        if(message==WM_INITDIALOG) {
            auto& edit=*reinterpret_cast<AliasEdit*>(l);
            SetWindowLongPtrW(dialog,DWLP_USER,l);
            edit.handle=dialog;
            const auto title=L"原标题："+edit.window.title;
            SetDlgItemTextW(dialog,IDC_ALIAS_TITLE,title.c_str());
            SendDlgItemMessageW(dialog,IDC_ALIAS_NAME,EM_SETLIMITTEXT,MaxAliasLength,0);
            SetDlgItemTextW(dialog,IDC_ALIAS_NAME,edit.window.alias.c_str());
            SetForegroundWindow(dialog);
            return TRUE;
        }
        auto* edit=reinterpret_cast<AliasEdit*>(GetWindowLongPtrW(dialog,DWLP_USER));
        if(!edit) return FALSE;
        if(message==WM_COMMAND && LOWORD(w)==IDOK) {
            wchar_t name[MaxAliasLength+1]{};
            GetDlgItemTextW(dialog,IDC_ALIAS_NAME,name,static_cast<int>(std::size(name)));
            const std::wstring_view value=name;
            const auto start=value.find_first_not_of(L" \t\r\n");
            if(start!=std::wstring_view::npos)
                edit->result=value.substr(start,value.find_last_not_of(L" \t\r\n")-start+1);
            EndDialog(dialog,IDOK);
            return TRUE;
        }
        if((message==WM_COMMAND && LOWORD(w)==IDCANCEL) || message==WM_CLOSE) {
            EndDialog(dialog,IDCANCEL);
            return TRUE;
        }
        if(message==WM_NCDESTROY) edit->handle=nullptr;
        return FALSE;
    }
};
struct App {
    HWND host{},origin{},aliasDialog{};
    Id originRoot{};
    HANDLE frameClock{};
    BinderTrace trace; Catalog catalog; Panel panel; Keyboard keyboard; Session session;
    layout::Controller layouts{catalog,keyboard};
    std::vector<Window> snapshot;
    MonitorChoice monitorChoice{};
    GroupDisplay groupDisplay{};
    Shortcut activeShortcut{noShortcut};
    bool enabled{},takeoverRequested{true},sessionNotifications{},aboutOpen{};
    bool slate{},grouping{},pendingRefresh{},selectionDirty{};
    unsigned chord{}; DWORD startedAt{},lastRefresh{};
    UINT taskbar{}; NOTIFYICONDATAW tray{};
    std::vector<HWINEVENTHOOK> events;
    HWINEVENTHOOK movement{};
    HHOOK layoutMouse{};
    static LRESULT CALLBACK mouseEvent(int code,WPARAM w,LPARAM l) {
        if(code==HC_ACTION && self) {
            auto pt=reinterpret_cast<MSLLHOOKSTRUCT*>(l)->pt;
            if(w==WM_LBUTTONDOWN || w==WM_RBUTTONDOWN || w==WM_MBUTTONDOWN || w==WM_XBUTTONDOWN)
                self->layouts.mouseDown(pt);
            else if((w==WM_LBUTTONUP || w==WM_RBUTTONUP) && self->layouts.dragging() &&
                    w==WPARAM(GetSystemMetrics(SM_SWAPBUTTON)?WM_RBUTTONUP:WM_LBUTTONUP))
                self->layouts.mouseUp(pt,self->layouts.snapHeld());
        }
        return CallNextHookEx(nullptr,code,w,l);
    }
    void stopMouse() {
        if(layoutMouse) {UnhookWindowsHookEx(layoutMouse);layoutMouse=nullptr;}
    }
    void syncMouse() {
        if(!layouts.wantsMouse()) stopMouse();
        else if(!layoutMouse) layoutMouse=SetWindowsHookExW(WH_MOUSE_LL,mouseEvent,GetModuleHandleW(nullptr),0);
    }
    static inline App* self{};
    void updateTray(DWORD op=NIM_MODIFY) {
        tray.cbSize=sizeof(tray); tray.hWnd=host; tray.uID=1;
        tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP; tray.uCallbackMessage=TrayMessage;
        tray.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1));
        if(!tray.hIcon) tray.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
        wcscpy_s(tray.szTip,enabled?L"PaneFerry · 运行中":takeoverRequested?L"PaneFerry · 正在恢复":L"PaneFerry · 已暂停");
        Shell_NotifyIconW(op,&tray);
    }
    void updateSameAppOrigin(HWND front) {
        keyboard.sameAppOrigin=catalog.switchableApp(catalog.identity(front)).empty()?nullptr:front;
    }
    void refresh() {
        catalog.refresh(); const auto& all=catalog.windows();
        updateSameAppOrigin(GetForegroundWindow());
        keyboard.hasWindows=!all.empty();
        layouts.catalogChanged();
        lastRefresh=GetTickCount();
    }
    void queueRefresh() {
        if(!pendingRefresh) pendingRefresh=SetTimer(host,CatalogTimer,35,nullptr)!=0;
    }
    void watchWindows() {
        if(!movement) movement=SetWinEventHook(EVENT_SYSTEM_MOVESIZESTART,EVENT_SYSTEM_MOVESIZEEND,nullptr,
            event,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
        if(events.size()==5)return;
        for(auto h:events) UnhookWinEvent(h);
        events.clear();
        for(auto range : {std::pair{EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND},std::pair{EVENT_SYSTEM_DESKTOPSWITCH,EVENT_SYSTEM_DESKTOPSWITCH},
                         std::pair{EVENT_OBJECT_CREATE,EVENT_OBJECT_HIDE},std::pair{EVENT_OBJECT_CLOAKED,EVENT_OBJECT_UNCLOAKED},
                         std::pair{EVENT_OBJECT_NAMECHANGE,EVENT_OBJECT_NAMECHANGE}}) {
            auto h=SetWinEventHook(range.first,range.second,nullptr,event,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
            if(h) events.push_back(h);
        }
    }
    bool start() {
        self=this; WNDCLASSW c{}; c.lpfnWndProc=proc; c.hInstance=GetModuleHandleW(nullptr); c.lpszClassName=L"PaneFerry.Host";
        if(!RegisterClassW(&c)) return false;
        host=CreateWindowExW(WS_EX_TOOLWINDOW,c.lpszClassName,L"PaneFerry",WS_POPUP,0,0,0,0,nullptr,nullptr,c.hInstance,nullptr);
        if(!host) return false;
        frameClock=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        layouts.start(host,[this]{syncMouse();});
        slate=slatePreference();
        layouts.theme(slate);
        monitorChoice=monitorPreference();
        grouping=groupByApp();
        groupDisplay=groupDisplayPreference();
        keyboard.mode=switchPreference();
        keyboard.shortcuts=shortcutPreference();
        taskbar=RegisterWindowMessageW(L"TaskbarCreated");
        resume(NIM_ADD);
        return true;
    }
    void end() {
        if(aliasDialog) EndDialog(aliasDialog,IDCANCEL);
        if(keyboard.menuOpen) EndMenu();
        keyboard.panelOpen=false; keyboard.requestedPin=0; keyboard.closingOrigin=nullptr;
        keyboard.dismiss(chord);
        KillTimer(host,ShowTimer); KillTimer(host,FrameTimer); if(frameClock) CancelWaitableTimer(frameClock);
        panel.hide(); session.cancel(); snapshot.clear(); origin=nullptr; selectionDirty=false;
    }
    void pause(UINT retryDelay=RecoveryDelay) {
        enabled=false; keyboard.ready=false; stopMouse(); layouts.reset(); end();
        KillTimer(host,RecoveryTimer);
        if(takeoverRequested) SetTimer(host,RecoveryTimer,retryDelay,nullptr);
        updateTray();
    }
    bool watchSession() {
        if(!sessionNotifications)
            sessionNotifications=WTSRegisterSessionNotification(host,NOTIFY_FOR_THIS_SESSION)!=FALSE;
        return sessionNotifications;
    }
    void resume(DWORD trayAction=NIM_MODIFY) {
        KillTimer(host,RecoveryTimer);
        if(!takeoverRequested) return;
        watchWindows();
        const bool desktopReady=catalog.initialize();
        const bool graphics=panel.handle()?panel.probe():panel.create(host);
        if(graphics) panel.theme(slate);
        refresh();
        enabled=graphics && desktopReady && events.size()==5 && keyboard.start(host);
        keyboard.ready=enabled && !aboutOpen;
        if(!watchSession() || !enabled) SetTimer(host,RecoveryTimer,RecoveryDelay,nullptr);
        updateTray(trayAction);
    }
    void stop() {
        KillTimer(host,RecoveryTimer);
        if(sessionNotifications) WTSUnRegisterSessionNotification(host);
        layouts.reset();
        stopMouse();
        if(movement) {UnhookWinEvent(movement);movement=nullptr;}
        keyboard.stop(); for(auto h:events) UnhookWinEvent(h); events.clear();
        Shell_NotifyIconW(NIM_DELETE,&tray); end(); panel.close(); if(frameClock) CloseHandle(frameClock); frameClock=nullptr; DestroyWindow(host); host=nullptr; self=nullptr;
    }
    bool ownsForeground() {
        HWND f=GetForegroundWindow();
        if(f==origin || (keyboard.menuOpen && (!f || GetWindowThreadProcessId(f,nullptr)==GetCurrentThreadId()))) return true;
        if(f && catalog.identity(f)==originRoot) return true;
        HWND closing=keyboard.closingOrigin;
        if(!closing || (f && IsWindowVisible(closing))) return false;
        // Windows chooses the new foreground after the user closes the original one.
        if(f && GetWindowThreadProcessId(f,nullptr)!=GetCurrentThreadId()) {
            origin=f; originRoot=catalog.identity(f);
            keyboard.pinnedOrigin=f; keyboard.closingOrigin=nullptr;
            for(const auto& w:snapshot) if(w.id()==originRoot && w.closeRequested) keyboard.closingOrigin=w.root;
        }
        return true;
    }
    bool desktopOK() const {
        // One live anchor identifies the desktop, including sessions started from the shell.
        for(const auto& w:snapshot) if(IsWindow(w.root)) return catalog.onDesktop(w.root);
        return true;
    }
    void invalidate(Window& item) {
        const Id id=item.id(); item.root=nullptr;
        session.closed(id,item.closeRequested);
    }
    bool scheduleFrame() {
        if(!frameClock) return SetTimer(host,FrameTimer,15,nullptr)!=0;
        LARGE_INTEGER due{}; due.QuadPart=-panel.nextFrameInterval();
        return SetWaitableTimer(frameClock,&due,0,nullptr,nullptr,FALSE)!=FALSE;
    }
    int run() {
        MSG msg{};
        for(;;) {
            for(unsigned batch=0;batch<64 && PeekMessageW(&msg,nullptr,0,0,PM_REMOVE);++batch) {
                if(msg.message==WM_QUIT)return static_cast<int>(msg.wParam);
                TranslateMessage(&msg); DispatchMessageW(&msg);
            }
            DWORD wait=MsgWaitForMultipleObjectsEx(frameClock?1:0,frameClock?&frameClock:nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(wait==WAIT_FAILED)return 4;
            if(frameClock && wait==WAIT_OBJECT_0 && session.active() && panel.visible()) {
                timer(FrameTimer); if(session.active() && panel.visible() && !scheduleFrame())pause();
            }
        }
    }
    void redraw(bool reveal=false) {
        if(!session.active()) { end(); return; }
        if(panel.visible()) {
            if(reveal) panel.reveal(session.selected());
            if(!panel.draw(session) || !panel.tick(session,true) || !scheduleFrame()) pause();
        }
    }
    void redrawItems(bool reveal=true) {
        if(panel.updateItems(snapshot,session)) redraw(reveal);
        else pause();
    }
    bool reconcile() {
        bool dirty=false;
        for(auto& w:snapshot) {
            if(!session.active()) break;
            if(!w.root) continue;
            Window live;
            if(!catalog.resolve(w,live)) { invalidate(w); dirty=true; }
            else if(w.closeRequested && live.target!=w.root && live.target!=w.target) {
                finish(w.id()); return false;
            }
            else if(live.target!=w.target || live.title!=w.title || live.alias!=w.alias) {
                w=std::move(live); dirty=true;
            }
        }
        if(!session.active()) { end(); return false; }
        if(dirty && panel.visible()) redrawItems();
        return session.active();
    }
    bool panelReady() {
        if(keyboard.menuOpen) return false;
        if(!session.active() || !panel.visible() || !ownsForeground() || !desktopOK()) { end(); return false; }
        return reconcile();
    }
    void pinPanel() {
        keyboard.requestedPin=chord;
        if(panel.setPinnedHint(true)) redraw();
    }
    void changeGroupView() {
        redrawItems();
    }
    void openGroup(int slot) {
        if(!session.enterGroup(slot)) return;
        keyboard.requestedPin=chord;
        panel.setPinnedHint(true);
        changeGroupView();
    }
    void finish(Id id) {
        auto it=std::find_if(snapshot.begin(),snapshot.end(),[&](const Window& w){return w.id()==id;});
        Window target{}; if(it!=snapshot.end()) target=*it;
        end();
        if(target.root) { bool accepted=catalog.activate(target); trace.point(accepted?"activation.requested":"activation.denied",target.root,GetForegroundWindow()); }
        queueRefresh();
    }
    void applyGrouping() {
        if(activeShortcut==sameApp) return;
        std::map<std::wstring_view,bool> byApp;
        std::vector<Id> order;
        std::vector<std::wstring_view> keys;
        order.reserve(snapshot.size()); keys.reserve(snapshot.size());
        for(const auto& item:snapshot) {
            if(!item.root) continue;
            order.push_back(item.id());
            if(item.appKey.empty()) { keys.emplace_back(); continue; }
            auto [entry,inserted]=byApp.try_emplace(item.appKey,false);
            if(inserted) {
                auto preference=appGrouping(item.appKey.c_str());
                entry->second=preference==AppGrouping::followDefault?grouping:preference==AppGrouping::always;
            }
            keys.emplace_back(entry->second?entry->first:std::wstring_view{});
        }
        session.groupBy(order,keys);
    }
    void show() {
        KillTimer(host,ShowTimer);
        if(!session.active() || keyboard.released==chord || panel.visible()) return;
        if(!ownsForeground() || !desktopOK()) { end(); return; }
        for(auto& item:snapshot) {
            DWORD pid{}; if(item.root && (GetWindowThreadProcessId(item.root,&pid)!=item.thread || pid!=item.pid)) invalidate(item);
        }
        if(!session.active()) { end(); return; }
        applyGrouping();
        HMONITOR monitor=MonitorFromWindow(origin,MONITOR_DEFAULTTOPRIMARY);
        POINT cursor{};
        if(monitorChoice==MonitorChoice::cursor && GetCursorPos(&cursor)) monitor=MonitorFromPoint(cursor,MONITOR_DEFAULTTONEAREST);
        trace.point("grid.request",origin,reinterpret_cast<HWND>(session.target()));
        panel.setPinnedHint(activeShortcut==winTab || keepPanelOpen(keyboard.mode.load(),GetTickCount()-startedAt));
        if(!panel.open(monitor,snapshot,session,groupDisplay)) {pause();return;}
        if(keyboard.released==chord || !ownsForeground())return;
        panel.showPrepared();
        keyboard.panelOpen=true;
        if(!panel.tick(session) || !scheduleFrame()) pause();
    }
    void key(Key key,unsigned serial,DWORD at) {
        trace.point(key==Key::release?"release":key==Key::cancel?"cancel":key==Key::previous?"previous":"navigation",GetForegroundWindow(),reinterpret_cast<HWND>(session.target()));
        if(!enabled || keyboard.menuOpen) return;
        if(chord!=serial) {
            end(); chord=serial;
            if(key!=Key::next && key!=Key::previous) return;
            startedAt=at; origin=keyboard.origin(serial,activeShortcut);
            originRoot=catalog.identity(origin);
            trace.point("begin",origin,GetForegroundWindow());
            if(!origin || !ownsForeground()) { end(); return; }
            if(activeShortcut==sameApp) {
                const auto app=catalog.switchableApp(originRoot);
                if(app.empty()) { end(); return; }
                for(const auto& w:catalog.windows()) if(w.appKey==app) snapshot.push_back(w);
            } else snapshot=catalog.windows();
            std::vector<Id> order; for(auto& w:snapshot) order.push_back(w.id());
            if(!session.begin(std::move(order),originRoot,key==Key::previous)) { end(); return; }
            if(activeShortcut==winTab || keyboard.mode==SwitchMode::alwaysPin) { show(); return; }
            auto age=GetTickCount()-at;
            if(!SetTimer(host,ShowTimer,age>=HoldDelay?1:HoldDelay-age,nullptr)) pause();
            return;
        }
        if(!session.active()) return;
        if(!ownsForeground() || key==Key::cancel) { end(); return; }
        if(key==Key::pin) {
            if(!desktopOK()) { end(); return; }
            if(!panel.visible()) show();
            else if(panel.setPinnedHint(true)) redraw();
            return;
        }
        if(key==Key::closeWindow || key==Key::endProcess) {
            const int slot=session.selected();
            windowAction(actionTargets(slot,panel.slotId(slot)),key==Key::endProcess);
            return;
        }
        if(key==Key::openGroup || key==Key::back || key==Key::groupMenu) {
            if(!panel.visible() || !panelReady()) return;
            if(key==Key::openGroup) openGroup(session.selected());
            if(key==Key::back && session.leaveGroup()) changeGroupView();
            if(key==Key::groupMenu) {
                panel.reveal(session.selected());
                windowMenu(session.selected(),panel.menuAnchor(session.selected()));
            }
            return;
        }
        if(key==Key::release || key==Key::confirm) {
            if(!desktopOK()) { trace.point("desktop.changed"); end(); return; }
            if(key==Key::release && panel.visible()) {
                panel.dispatchPendingClick(startedAt,at);
                if(!session.active() || chord!=serial) return;
                if(keyboard.requestedPin==chord) return;
            }
            // activate() validates the chosen HWND and resolves its current modal target.
            // A closed, unpainted target can never authorize a different window here.
            if(session.needsPresentation() && panel.selectionShownBy(session.target(),at)) session.presented(session.target());
            finish(session.release()); return;
        }
        Move m=key==Key::next?Move::next:key==Key::previous?Move::previous:key==Key::left?Move::left:
               key==Key::right?Move::right:key==Key::up?Move::up:Move::down;
        if(m!=Move::next && m!=Move::previous && !panel.visible()) show();
        const auto positions=panel.visible()?panel.positions():std::span<const CardPosition>{};
        session.navigate(m,positions);
        if(!panel.visible()) show();
        else if(!selectionDirty) {
            selectionDirty=true;
            if(frameClock) { LARGE_INTEGER due{}; due.QuadPart=-10000; SetWaitableTimer(frameClock,&due,0,nullptr,nullptr,FALSE); }
        }
    }
    void timer(UINT_PTR id) {
        if(id==RecoveryTimer) {
            if(!takeoverRequested) return;
            if(!enabled) resume();
            else if(watchSession()) KillTimer(host,id);
        } else if(id==CatalogTimer) {
            KillTimer(host,id); pendingRefresh=false; refresh(); if(session.active()) reconcile();
        } else if(id==ShowTimer) show();
        else if(id==FrameTimer && session.active()) {
            if(keyboard.menuOpen) return;
            if(!ownsForeground() || !panel.sameMonitor()) { end(); return; }
            if(GetTickCount()-lastRefresh>200) {
                lastRefresh=GetTickCount();
                if(!desktopOK()) { trace.point("desktop.changed"); end(); return; }
                if(!reconcile()) return;
            }
            bool changed=selectionDirty; selectionDirty=false;
            if(changed) panel.reveal(session.selected());
            changed=panel.setPinnedHint(activeShortcut==winTab || keyboard.requestedPin==chord || keepPanelOpen(keyboard.mode.load(),GetTickCount()-startedAt)) || changed;
            if(changed && !panel.draw(session)) { pause();return; }
            if(!panel.tick(session,changed)) { pause(); return; }
        }
    }
    static HBITMAP swatch(COLORREF color) {
        BITMAPINFO info{}; auto& header=info.bmiHeader;
        header.biSize=sizeof(header); header.biWidth=16; header.biHeight=-16;
        header.biPlanes=1; header.biBitCount=32; header.biCompression=BI_RGB;
        DWORD* pixels{}; auto bmp=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&pixels),nullptr,0);
        if(!bmp) return nullptr;
        for(int y=0;y<16;++y) for(int x=0;x<16;++x) {
            int dx=2*x-15,dy=2*y-15;
            pixels[y*16+x]=(dx*dx+dy*dy<=144)?(0xff000000u|(GetRValue(color)<<16)|(GetGValue(color)<<8)|GetBValue(color)):0;
        }
        return bmp;
    }
    std::vector<Window> actionTargets(int slot,Id expected) {
        if(!expected || !panelReady() || panel.slotId(slot)!=expected) return {};
        auto members=session.groupMembers(slot);
        if(members.empty()) members={&expected,1};
        std::vector<Window> targets;
        for(const auto& w:snapshot)
            if(w.root && std::find(members.begin(),members.end(),w.id())!=members.end()) targets.push_back(w);
        return targets;
    }
    void rememberClose(Id id) {
        auto item=std::find_if(snapshot.begin(),snapshot.end(),[&](const Window& w){return w.id()==id;});
        if(item==snapshot.end()) return;
        item->closeRequested=true;
        if(id==originRoot) keyboard.closingOrigin=item->root;
    }
    void restoreFront(HWND front) {
        HWND focus=GetForegroundWindow();
        if(focus!=front && (!focus || GetWindowThreadProcessId(focus,nullptr)==GetCurrentThreadId()) &&
           IsWindow(front) && SetForegroundWindow(front)) {
            DWORD_PTR ignored{};
            SendMessageTimeoutW(front,WM_NULL,0,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,100,&ignored);
        }
    }
    std::wstring confirmEndProcesses(const std::vector<Window>& targets) {
        struct Process {
            std::unique_ptr<void,decltype(&CloseHandle)> handle{nullptr,CloseHandle};
            std::wstring name;
            std::vector<Window> members;
            int windowCount{};
        };
        std::map<DWORD,Process> processes;
        for(const auto& target:targets) {
            Window live;
            if(!catalog.resolve(target,live)) continue;
            const DWORD pid=live.appProcessId();
            if(!pid || pid==GetCurrentProcessId()) return L"无法确定「"+live.title+L"」的独立应用进程。";
            auto [it,first]=processes.try_emplace(pid);
            auto& process=it->second;
            if(first) {
                process.handle.reset(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE|SYNCHRONIZE,FALSE,pid));
                if(!process.handle) {
                    if(GetLastError()==ERROR_INVALID_PARAMETER) { processes.erase(it); continue; }
                    return L"无法打开 PID "+std::to_wstring(pid)+L"，可能需要更高权限。";
                }
                wchar_t path[32768]; DWORD length=static_cast<DWORD>(std::size(path));
                BOOL critical{};
                if(!QueryFullProcessImageNameW(process.handle.get(),0,path,&length) || !IsProcessCritical(process.handle.get(),&critical))
                    return L"无法核实 PID "+std::to_wstring(pid)+L" 的进程信息。";
                const wchar_t* slash=wcsrchr(path,L'\\');
                process.name=slash?slash+1:path;
                if(critical || _wcsicmp(process.name.c_str(),L"ApplicationFrameHost.exe")==0)
                    return process.name+L" 是 Windows 系统进程，请使用「关闭窗口」。";
            }
            process.members.push_back(std::move(live));
        }
        if(processes.empty()) return {};
        refresh();
        int total=0,outside=0;
        for(const auto& w:catalog.windows()) {
            auto it=processes.find(w.appProcessId());
            if(it==processes.end()) continue;
            ++it->second.windowCount; ++total;
            const auto& members=it->second.members;
            if(std::none_of(members.begin(),members.end(),[&](const Window& member){return member.id()==w.id();})) ++outside;
        }
        std::erase_if(processes,[](const auto& entry){return entry.second.windowCount==0;});
        if(processes.empty()) return {};
        const bool group=targets.size()>1;
        const auto& [firstPid,first]=*processes.begin();
        const auto heading=group?L"结束此组的 "+std::to_wstring(processes.size())+L" 个进程？":L"结束 "+first.name+L"？";
        std::wstring message;
        if(group) {
            message=L"当前桌面有 "+std::to_wstring(total)+L" 个窗口会受影响";
            if(outside) message+=L"，其中 "+std::to_wstring(outside)+L" 个在组外";
            message+=L"。这些进程的所有窗口都会关闭，未保存的更改会丢失。\n";
            for(const auto& [pid,process]:processes)
                message+=L"\n"+process.name+L"（PID "+std::to_wstring(pid)+L"） · "+std::to_wstring(process.windowCount)+L" 个窗口";
        } else {
            message=L"当前桌面有 "+std::to_wstring(total)+L" 个窗口属于此进程（PID "+std::to_wstring(firstPid)+L"）。"
                L"结束后，该进程的所有窗口都会关闭，未保存的更改会丢失。";
        }
        DWORD shellPid{}; GetWindowThreadProcessId(GetShellWindow(),&shellPid);
        if(processes.contains(shellPid)) message+=L"\n\n"+processes.at(shellPid).name+L" 也管理 Windows 桌面和任务栏。";
        constexpr int endId=100;
        const TASKDIALOG_BUTTON button{endId,L"结束进程"};
        TASKDIALOGCONFIG confirm{sizeof(confirm)};
        confirm.hwndParent=panel.handle(); confirm.pszWindowTitle=L"PaneFerry"; confirm.pszMainIcon=TD_WARNING_ICON;
        confirm.dwFlags=TDF_POSITION_RELATIVE_TO_WINDOW|TDF_ALLOW_DIALOG_CANCELLATION;
        confirm.pszMainInstruction=heading.c_str(); confirm.pszContent=message.c_str();
        confirm.dwCommonButtons=TDCBF_CANCEL_BUTTON; confirm.nDefaultButton=IDCANCEL; confirm.cButtons=1; confirm.pButtons=&button;
        confirm.lpCallbackData=reinterpret_cast<LONG_PTR>(&keyboard);
        confirm.pfCallback=[](HWND dialog,UINT event,WPARAM,LPARAM,LONG_PTR data)->HRESULT {
            auto& keys=*reinterpret_cast<Keyboard*>(data);
            if(event==TDN_CREATED) { keys.confirmation=dialog; SetForegroundWindow(dialog); }
            if(event==TDN_DESTROYED) keys.confirmation=nullptr;
            return S_OK;
        };
        const unsigned serial=chord;
        int choice{};
        if(FAILED(TaskDialogIndirect(&confirm,&choice,nullptr,nullptr))) return L"无法打开结束进程确认框。";
        if(choice!=endId || serial!=chord || !session.active()) return {};
        std::wstring failed;
        for(auto& [pid,process]:processes) {
            if(WaitForSingleObject(process.handle.get(),0)!=WAIT_TIMEOUT) continue;
            if(std::none_of(process.members.begin(),process.members.end(),[&](const Window& member){
                Window live; return catalog.resolve(member,live) && live.appProcessId()==pid;
            })) continue;
            // A hosted window can lose its content HWND as soon as termination starts.
            std::vector<Id> affected;
            for(const auto& w:snapshot) if(w.root && w.appProcessId()==pid) affected.push_back(w.id());
            BOOL critical{};
            if(!IsProcessCritical(process.handle.get(),&critical) || critical || !TerminateProcess(process.handle.get(),1))
                failed+=L"\n"+process.name+L"（PID "+std::to_wstring(pid)+L"）";
            else for(Id id:affected) rememberClose(id);
        }
        return failed.empty()?L"":L"Windows 未能结束以下进程。"+failed;
    }
    void windowAction(const std::vector<Window>& targets,bool force) {
        if(targets.empty()) return;
        pinPanel();
        if(!session.active()) return;
        std::wstring error;
        Id modal{};
        if(!force) {
            int failed=0;
            for(const auto& target:targets) {
                Window live;
                if(!catalog.resolve(target,live)) continue;
                if(live.target!=live.root) { if(!modal) modal=live.id(); continue; }
                trace.point("window.close",live.root);
                if(PostMessageW(live.root,WM_CLOSE,0,0)) rememberClose(live.id());
                else ++failed;
            }
            queueRefresh();
            if(!failed) { if(modal) finish(modal); return; }
            error=L"有 "+std::to_wstring(failed)+L" 个窗口未能接收关闭请求，可能需要更高权限。";
        }
        HWND front=GetForegroundWindow();
        keyboard.menuOpen=true;
        SetForegroundWindow(host);
        if(force) {
            trace.point("process.confirm",targets.front().root);
            error=confirmEndProcesses(targets);
        }
        if(!error.empty()) MessageBoxW(panel.handle(),error.c_str(),L"PaneFerry",MB_OK|MB_ICONWARNING);
        restoreFront(front);
        keyboard.menuOpen=false;
        if(modal && session.active()) finish(modal);
        queueRefresh();
    }
    void windowMenu(int slot,POINT pt) {
        const auto targets=actionTargets(slot,panel.slotId(slot));
        if(targets.empty()) return;
        const bool group=targets.size()>1;
        const auto& window=targets.front();
        const auto& appKey=window.appKey;
        const bool canAlias=!group && (panel.isGroupChild(slot) || !window.alias.empty());
        constexpr UINT EditAlias=6;
        HMENU popup=CreatePopupMenu(); if(!popup) return;
        if(canAlias) {
            AppendMenuW(popup,MF_STRING,EditAlias,window.alias.empty()?L"设置窗口别名…":L"编辑窗口别名…");
            AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
        }
        AppendMenuW(popup,MF_STRING,4,group?L"关闭组内全部窗口\tDel":L"关闭窗口\tDel");
        AppendMenuW(popup,MF_STRING,5,group?L"结束组内进程…\tShift+Del":L"结束进程…\tShift+Del");
        const auto current=appKey.empty()?AppGrouping::followDefault:appGrouping(appKey.c_str());
        if(!appKey.empty()) {
            AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
            AppendMenuW(popup,MF_STRING|MF_DISABLED,0,L"此应用的窗口分组");
            AppendMenuW(popup,MF_SEPARATOR,0,nullptr);
            AppendMenuW(popup,MF_STRING,1,L"跟随全局设置");
            AppendMenuW(popup,MF_STRING,2,L"始终分组");
            AppendMenuW(popup,MF_STRING,3,L"从不分组");
            CheckMenuRadioItem(popup,1,3,1+static_cast<UINT>(current),MF_BYCOMMAND);
        }
        pinPanel();
        if(!session.active()) { DestroyMenu(popup); return; }
        const auto serial=chord;
        HWND front=GetForegroundWindow();
        keyboard.menuOpen=true; SetForegroundWindow(host);
        const auto cmd=TrackPopupMenuEx(popup,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,host,nullptr);
        DestroyMenu(popup);
        PostMessageW(host,WM_NULL,0,0);
        std::optional<std::wstring> alias;
        if(cmd==EditAlias && chord==serial && session.active()) {
            Window live;
            if(catalog.resolve(window,live)) {
                AliasEdit edit{live,aliasDialog,{}};
                const auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_WINDOW_ALIAS),
                    panel.handle(),AliasEdit::dialogProc,reinterpret_cast<LPARAM>(&edit));
                if(result==IDOK) alias=std::move(edit.result);
                else if(result==-1) MessageBoxW(host,L"无法打开窗口别名编辑框。",L"PaneFerry",MB_ICONWARNING);
            }
        }
        const bool changed=cmd>=1 && cmd<=3 && cmd!=1+static_cast<int>(current);
        const bool saved=changed && saveAppGrouping(appKey.c_str(),static_cast<AppGrouping>(cmd-1));
        if(changed && !saved) MessageBoxW(host,L"无法保存此应用的分组方式。",L"PaneFerry",MB_ICONWARNING);
        restoreFront(front);
        keyboard.menuOpen=false;
        if(chord!=serial) return;
        if(alias && panelReady()) {
            auto item=std::find_if(snapshot.begin(),snapshot.end(),[&](const Window& w){return w.root==window.root;});
            if(item!=snapshot.end() && catalog.setAlias(*item,*alias)) {
                item->alias=std::move(*alias);
                redrawItems(false);
            }
        } else if(cmd==4 || cmd==5) {
            if(panelReady()) windowAction(targets,cmd==5);
        }
        else if(saved && panelReady()) {
            const bool detail=session.inGroup();
            applyGrouping();
            if(detail) session.enterGroup(session.selected());
            changeGroupView();
        }
    }
    void menu() {
        layouts.close();
        end();
        HMENU menu=CreatePopupMenu(), palettes=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING|MF_DISABLED,0,tray.szTip);
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,1,takeoverRequested?L"暂停接管":L"重新启用");
        AppendMenuW(menu,MF_STRING|(isStartup()?MF_CHECKED:0),2,L"开机启动");
        constexpr UINT shortcutBase=20;
        const unsigned shortcuts=keyboard.shortcuts.load();
        HMENU keys=CreatePopupMenu();
        for(auto [key,label]:{std::pair{altTab,L"Alt+Tab　切换窗口"},std::pair{winTab,L"Win+Tab　打开窗口网格"},
                              std::pair{sameApp,L"Alt+`　切换同应用窗口"}})
            AppendMenuW(keys,MF_STRING|((shortcuts&key)?MF_CHECKED:0),shortcutBase+key,label);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(keys),L"接管快捷键");
        AppendMenuW(menu,MF_STRING,15,L"窗口布局快捷键…");
        HMENU modes=CreatePopupMenu();
        constexpr UINT firstMode=6, lastMode=8;
        AppendMenuW(modes,MF_STRING,firstMode,L"松开快捷键切换");
        AppendMenuW(modes,MF_STRING,firstMode+1,L"长按时固定窗口");
        AppendMenuW(modes,MF_STRING,lastMode,L"总是固定窗口");
        CheckMenuRadioItem(modes,firstMode,lastMode,firstMode+static_cast<UINT>(keyboard.mode.load()),MF_BYCOMMAND);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(modes),L"切换方式");
        constexpr UINT firstMonitor=10,lastMonitor=11;
        HMENU monitors=CreatePopupMenu();
        AppendMenuW(monitors,MF_STRING,firstMonitor,L"活动窗口所在显示器");
        AppendMenuW(monitors,MF_STRING,lastMonitor,L"光标所在显示器");
        CheckMenuRadioItem(monitors,firstMonitor,lastMonitor,firstMonitor+static_cast<UINT>(monitorChoice),MF_BYCOMMAND);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(monitors),L"显示在");
        constexpr UINT groupToggle=9;
        AppendMenuW(menu,MF_STRING|(grouping?MF_CHECKED:0),groupToggle,L"同应用窗口分组");
        constexpr UINT firstGroupDisplay=12,lastGroupDisplay=13;
        HMENU groupDisplays=CreatePopupMenu();
        AppendMenuW(groupDisplays,MF_STRING,firstGroupDisplay,L"点击进入子页");
        AppendMenuW(groupDisplays,MF_STRING,lastGroupDisplay,L"悬停在下方展开");
        CheckMenuRadioItem(groupDisplays,firstGroupDisplay,lastGroupDisplay,firstGroupDisplay+static_cast<UINT>(groupDisplay),MF_BYCOMMAND);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(groupDisplays),L"组内窗口展示");
        AppendMenuW(palettes,MF_STRING,3,L"雾青"); AppendMenuW(palettes,MF_STRING,4,L"岩蓝");
        HBITMAP swatches[]={swatch(RGB(40,105,84)),swatch(RGB(64,99,148))};
        for(UINT i=0;i<2;++i) {
            MENUITEMINFOW item{sizeof(item)}; item.fMask=MIIM_BITMAP; item.hbmpItem=swatches[i];
            SetMenuItemInfoW(palettes,i+3,FALSE,&item);
        }
        CheckMenuRadioItem(palettes,3,4,slate?4:3,MF_BYCOMMAND);
        AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(palettes),L"界面配色");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr); AppendMenuW(menu,MF_STRING,14,L"关于 PaneFerry");
        AppendMenuW(menu,MF_STRING,5,L"退出 PaneFerry");
        POINT pt{}; GetCursorPos(&pt); SetForegroundWindow(host);
        auto cmd=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,pt.x,pt.y,host,nullptr);
        DestroyMenu(menu); for(auto bmp:swatches) if(bmp) DeleteObject(bmp);
        PostMessageW(host,WM_NULL,0,0);
        if(cmd==1) {
            takeoverRequested=!takeoverRequested;
            if(takeoverRequested) resume(); else pause();
        }
        if(cmd==2 && !startup(!isStartup())) MessageBoxW(host,L"无法保存开机启动选项。",L"PaneFerry",MB_ICONWARNING);
        if(cmd==shortcutBase+altTab || cmd==shortcutBase+winTab || cmd==shortcutBase+sameApp) {
            const unsigned next=shortcuts^(cmd-shortcutBase);
            if(saveShortcuts(next)) keyboard.shortcuts=next;
            else MessageBoxW(host,L"无法保存快捷键设置。",L"PaneFerry",MB_ICONWARNING);
        }
        if(cmd>=firstMode && cmd<=lastMode) {
            auto next=static_cast<SwitchMode>(cmd-firstMode);
            if(saveSwitchMode(next)) keyboard.mode=next;
            else MessageBoxW(host,L"无法保存切换方式。",L"PaneFerry",MB_ICONWARNING);
        }
        if(cmd>=firstMonitor && cmd<=lastMonitor) {
            const auto choice=static_cast<MonitorChoice>(cmd-firstMonitor);
            if(saveMonitorChoice(choice)) monitorChoice=choice;
            else MessageBoxW(host,L"无法保存显示位置。",L"PaneFerry",MB_ICONWARNING);
        }
        if(cmd==groupToggle) {
            if(saveGroupByApp(!grouping)) grouping=!grouping;
            else MessageBoxW(host,L"无法保存同应用窗口分组。",L"PaneFerry",MB_ICONWARNING);
        }
        if(cmd>=firstGroupDisplay && cmd<=lastGroupDisplay) {
            const auto display=static_cast<GroupDisplay>(cmd-firstGroupDisplay);
            if(saveGroupDisplay(display)) groupDisplay=display;
            else MessageBoxW(host,L"无法保存组内窗口展示方式。",L"PaneFerry",MB_ICONWARNING);
        }
        if(cmd==3 || cmd==4) {
            bool next=cmd==4;
            if(savePalette(next)) {
                slate=next; panel.theme(slate); layouts.theme(slate);
            } else MessageBoxW(host,L"无法保存界面配色。",L"PaneFerry",MB_ICONWARNING);
        }
        if(cmd==14) { aboutOpen=true; keyboard.ready=false; showAbout(host); aboutOpen=false; keyboard.ready=enabled; }
        if(cmd==15) {aboutOpen=true; keyboard.ready=false; layouts.settings(); aboutOpen=false; keyboard.ready=enabled;}
        if(cmd==5) PostQuitMessage(0);
    }
    static void CALLBACK event(HWINEVENTHOOK,DWORD ev,HWND h,LONG object,LONG child,DWORD,DWORD at) {
        App* a=self; if(!a) return;
        if(ev==EVENT_SYSTEM_MOVESIZESTART || ev==EVENT_SYSTEM_MOVESIZEEND) {
            if(a->enabled) a->layouts.event(ev,h);
            a->syncMouse();
            return;
        }
        if(ev==EVENT_SYSTEM_DESKTOPSWITCH) { a->stopMouse(); a->layouts.reset(); a->end(); a->queueRefresh(); return; }
        if(ev==EVENT_SYSTEM_FOREGROUND || (ev==EVENT_OBJECT_DESTROY && object==OBJID_WINDOW && child==CHILDID_SELF))
            a->layouts.event(ev,h);
        if(a->layoutMouse && !a->layouts.wantsMouse()) a->stopMouse();
        if(ev==EVENT_SYSTEM_FOREGROUND) {
            if(a->session.active()) a->trace.point("foreground.event",h,a->origin);
            if(a->session.active() && static_cast<LONG>(at-a->startedAt)>=0 && !a->ownsForeground()) a->end();
            a->catalog.foreground(h); a->updateSameAppOrigin(h); a->queueRefresh(); return;
        }
        if(!h || object!=OBJID_WINDOW || child!=CHILDID_SELF) return;
        if(ev!=EVENT_OBJECT_DESTROY && GetAncestor(h,GA_ROOT)!=h) return;
        if(ev==EVENT_OBJECT_DESTROY) {
            a->catalog.destroyed(h);
            auto item=std::find_if(a->snapshot.begin(),a->snapshot.end(),[&](const Window& w){return w.root==h;});
            if(a->session.active() && item!=a->snapshot.end()) {
                a->invalidate(*item);
                if(!a->session.active()) a->end();
                else if(a->panel.visible()) a->redrawItems();
            }
        }
        a->queueRefresh();
    }
    static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l) {
        App* a=self; if(!a) return DefWindowProcW(h,msg,w,l);
        if(msg==a->taskbar && a->taskbar) {
            a->updateTray(NIM_ADD);
            if(a->takeoverRequested) a->pause(USER_TIMER_MINIMUM);
            return 0;
        }
        switch(msg) {
            case InputMessage: a->key(static_cast<Key>(LOWORD(w)),HIWORD(w),static_cast<DWORD>(l)); return 0;
            case layout::LayoutArm: if(a->enabled && a->keyboard.ready) a->layouts.armDrag();return 0;
            case layout::LayoutKey: a->layouts.key(int(w));return 0;
            case layout::LayoutCommand:
                if(!a->enabled || !a->keyboard.ready) {a->layouts.close();return 0;}
                if(w==WPARAM(layout::Action::panel) && !l) {
                    HWND selected=nullptr;
                    if(a->session.active() && a->ownsForeground()) {
                        if(a->session.groupSize(a->session.selected())>1) {
                            a->openGroup(a->session.selected());
                            a->keyboard.layoutOpen=false;
                            return 0;
                        }
                        for(auto& item:a->snapshot) if(item.id()==a->session.target()) {
                            Window live;
                            if(a->catalog.resolve(item,live)) selected=live.root;
                            break;
                        }
                    }
                    a->end();
                    a->layouts.open(selected,a->slate);
                } else if(!a->session.active()) a->layouts.command(static_cast<layout::Action>(w),reinterpret_cast<HWND>(l));
                return 0;
            case WM_TIMER:
                a->layouts.timer(w);
                if(w==layout::DragTimer || w==layout::WatchTimer) a->syncMouse();
                a->timer(w);return 0;
            case WM_POWERBROADCAST:
                if((w==PBT_APMRESUMEAUTOMATIC || w==PBT_APMRESUMESUSPEND) && a->takeoverRequested)
                    a->pause(USER_TIMER_MINIMUM);
                return TRUE;
            case WM_WTSSESSION_CHANGE:
                if((w==WTS_SESSION_UNLOCK || w==WTS_CONSOLE_CONNECT || w==WTS_REMOTE_CONNECT) && a->takeoverRequested)
                    a->pause(USER_TIMER_MINIMUM);
                return 0;
            case PanelPin: if(a->panelReady()) a->pinPanel(); return 0;
            case PanelCloseWindow: a->windowAction(a->actionTargets(static_cast<int>(w),static_cast<Id>(l)),false); return 0;
            case PanelClick: {
                const int slot=static_cast<int>(w);
                const Id expected=a->panel.slotId(slot);
                const bool group=a->groupDisplay==GroupDisplay::page && a->session.groupSize(slot)>1;
                if(expected && a->panelReady() && a->panel.slotId(slot)==expected) {
                    if(group) a->openGroup(slot);
                    else if(slot>=static_cast<int>(a->session.slots().size())) a->finish(expected);
                    else if(auto id=a->session.click(slot)) a->finish(id);
                }
                return 0;
            }
            case PanelBack:
                if(a->panelReady() && a->session.leaveGroup()) a->changeGroupView();
                return 0;
            case PanelContext:
                a->windowMenu(static_cast<int>(w),{GET_X_LPARAM(l),GET_Y_LPARAM(l)});
                return 0;
            case PanelHoverGroup: {
                const int slot=static_cast<int>(w);
                const Id expected=a->panel.slotId(slot);
                if(expected && a->panelReady() && a->panel.slotId(slot)==expected) {
                    const auto result=a->panel.showInlineGroup(slot,a->snapshot,a->session);
                    if(FAILED(result)) a->pause();
                    else if(result==S_OK) a->redraw();
                }
                return 0;
            }
            case PanelLayout:
                if(a->panel.visible() && a->session.active()) {
                    if(w && !a->panel.relayout()) a->pause();
                    else a->redraw(w!=0);
                } return 0;
            case WM_DISPLAYCHANGE:
                a->stopMouse();a->layouts.reset();
                if(a->panel.visible()) {
                    if(!a->panel.sameMonitor()) a->end();
                    else if(!a->panel.relayout()) a->pause();
                    else a->redraw(true);
                } a->queueRefresh(); return 0;
            case WM_SETTINGCHANGE: case WM_THEMECHANGED:
                if(msg==WM_SETTINGCHANGE && w==SPI_SETWORKAREA) {a->stopMouse();a->layouts.reset();}
                if(a->panel.handle()) { a->panel.theme(a->slate); if(a->panel.visible()) a->redraw(); } return 0;
            case TrayMessage:
                if(l==WM_RBUTTONUP || l==WM_LBUTTONUP || l==NIN_KEYSELECT) a->menu(); return 0;
            case WM_CLOSE: a->end(); PostQuitMessage(0); return 0;
        }
        return DefWindowProcW(h,msg,w,l);
    }
};
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE lock=CreateMutexW(nullptr,FALSE,L"Local\\PaneFerry.Singleton");
    if(!lock) return 1;
    if(GetLastError()==ERROR_ALREADY_EXISTS) { CloseHandle(lock); return 0; }
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) { CloseHandle(lock); return 2; }
    int result=0;
    {
        ferry::App app;
        if(app.start()) { result=app.run(); app.stop(); }
        else result=3;
    }
    CoUninitialize(); CloseHandle(lock); return result;
}
