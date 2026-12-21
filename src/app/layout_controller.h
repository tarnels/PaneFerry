#pragma once
#include "windows/placement.h"
#include "windows/catalog.h"
#include "input/keyboard.h"
#include <functional>
#include "ui/layout_panel.h"
#include "layout/drop.h"
#include <map>

namespace ferry::layout {
constexpr UINT_PTR VerifyTimer=61, DragTimer=62, RecoveryCheck=63, WatchTimer=64, RevealTimer=65;
struct Group {
    Spec spec;
    std::array<Ref,4> members{};
    int index(HWND h) const {
        for(int i=0;i<4;++i) if(h && members[i].h==h) return i;
        return -1;
    }
};
struct Drag {
    Snapshot start;
    Screen screen;
    int slot{-1};
    std::array<Snapshot,4> original{};
    Limits limits{};
    Spec latest;
    std::array<Box,4> sent{};
    bool resizing{},freeResize{},moved{},preview{};
    HMONITOR over{};
    int target{-1};
    Ref peer;
    Group destination;
    Drop drop{Drop::none};
    DWORD started{},releaseTime{};
    bool released{},snapAtRelease{},customMove{};
    POINT releasePoint{};
};
class Controller {
public:
    Controller(Catalog& catalog,Keyboard& keys,HKEY preferences=HKEY_CURRENT_USER)
        :catalog_(catalog),keys_(keys),preferences_(preferences){}
    void start(HWND host,std::function<void()> panelVisibilityChanged={});
    void settings();
    void command(Action action,HWND front);
    void move(Action action,HWND h);
    void timer(UINT_PTR id);
    void reset();
    void open(HWND source,bool slate);
    void key(int key);
    void close();
    void catalogChanged();
    void event(DWORD event,HWND h);
    void armDrag();
    void beginDrag(HWND h);
    bool snapHeld() const;
    void mouseDown(POINT pt) {if(anchor_) panel_.mouseDown(pt);}
    void mouseUp(POINT pt,bool snap);
    bool wantsMouse() const {return anchor_ || dragging();}
    bool dragging() const {return drag_.has_value();}
    void sampleDrag(POINT pt,bool absorb,bool end);
    void theme(bool slate){view_.slate=slate;}
private:
    HWND host_{};
    Catalog& catalog_;
    Keyboard& keys_;
    HKEY preferences_;
    Bindings bindings_{defaults};
    LayoutPanel panel_;
    std::function<void()> panelVisibilityChanged_;
    Overlay overlay_;
    View view_;
    Ref source_,lastPlaced_;
    HWND anchor_{};
    struct FinishRequest {
        HMONITOR display{};
        Ref preferred;
        HWND foreground{};
    };
    std::optional<FinishRequest> finishAfterMove_;
    struct Presentation {
        std::vector<MoveRequest> windows;
        HWND foreground{};
        int pass{};
        bool activate{},restore{};
    };
    Presentation showing_;
    void showMembers();
    void stopShowing();
    bool showing(HWND h) const;
    std::array<Snapshot,4> preview_{};
    void cancelPreview();
    void present(HMONITOR target,Ref preferred,bool activate=false);
    void finishPanel();
    std::map<HMONITOR,Group> groups_;
    std::map<std::pair<HMONITOR,Pattern>,Spec> memory_;
    std::map<HMONITOR,std::wstring> deviceKeys_;
    std::map<std::wstring,std::wstring> appNames_;
    std::optional<Drag> drag_;
    Snapshot probe_{};
    POINT probePoint_{};
    void watchDrag();
    void updateDrag(bool end);
    void cancelDrag();
    void resizeDrag(Drag& d,Box current,bool end);
    void moveDrag(Drag& d,POINT pt,bool absorb,bool end);
    Group targetGroup(const Screen& screen,Pattern fallback);
    void transfer(Snapshot source,const Screen& screen,Group group,int slot,
                  std::function<void(bool)> done={});
    std::vector<Screen> displays_;
    unsigned generation_{};
    std::vector<MoveRequest> pending_;
    std::vector<Snapshot> recovering_;
    void display(int index);
    void render();
    bool listWindows();
    void assign(int control,int slot);
    void place(Ref window);
    void detach(HWND h);
    void change(Spec spec,bool commit);
    void select(Pattern p);
    void applied(const Screen& screen,const Spec& spec);
    Spec remembered(const Screen& screen,Pattern p);
    ULONGLONG issued_{};
    std::function<void(bool)> done_;
    void submit(std::vector<MoveRequest> requests,std::function<void(bool)> done);
    void finish(bool success,HWND interrupted=nullptr);
    void warning(const wchar_t* reason);
};
}
