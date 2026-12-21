#pragma once
#include "layout/zones.h"
#include "windows/placement.h"
#include <dwmapi.h>
#include <functional>

namespace ferry::layout {
struct Tile {
    Ref ref;
    std::wstring title,detail;
    HICON icon{};
    bool local{},member{};
    int slot{-1};
    bool operator==(const Tile&) const = default;
};
struct View {
    Screen screen;
    int display{},total{},selected{},candidate{};
    Spec spec;
    Limits limits{};
    std::array<std::wstring,4> occupants;
    std::array<bool,4> blocked{};
    std::wstring title,notice;
    std::vector<Tile> choices;
    bool picking{},slate{},busy{},existing{},grid{true};
};
enum Control {Cell=500,Choice=600,PrevPage=700,NextPage,GridView,ListView};
constexpr int pageSize=6;
class Overlay {
    HWND window_{};
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM);
    std::vector<Box> cells_;
    std::wstring label_;
    int selected_{-1};
    bool invalid_{};
public:
    ~Overlay();
    void show(Box work,const std::vector<Box>& cells,int selected,const std::wstring& label,bool invalid);
    void hide();
};
class LayoutPanel {
public:
    ~LayoutPanel();
    bool show(const View& view);
    void hide();
    void mouseDown(POINT screen);
    bool dragging() const {return drag_>=0 || payload_>=0;}
    std::function<void(int)> press;
    std::function<void(int,int)> assign;
    std::function<void(Spec,bool)> resize;
private:
    HWND window_{};
    unsigned session_{};
    View view_;
    Box diagram_;
    double scale_{1};
    int drag_{-1},payload_{-1},hover_{-1};
    bool moving_{};
    POINT down_{};
    void cancelPayload();
    void track(POINT pt,bool end);
    static LRESULT CALLBACK tileProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    Spec initial_;
    std::vector<HWND> buttons_;
    struct Preview {
        int id;
        HTHUMBNAIL handle;
        Box image;
    };
    std::vector<Preview> previews_;
    void addPreview(int id,Ref ref,Box button);
    void fitPreview(Preview& preview,Box button);
    const Tile* dragSource() const;
    HWND dragCard_{};
    void moveCard(POINT pt);
    void clearCard();
    struct DropPreview {
        HWND window{};
        HTHUMBNAIL thumbnail{};
        void show(HWND panel,Ref source,Box cell);
        void clear();
    };
    std::array<DropPreview,2> dropPreviews_{};
    void previewDrop(int slot);
    HFONT font_{},heading_{},small_{};
    bool dark_{};
    COLORREF ink_{},muted_{},accent_{},bg_{},surface_{},tint_{};
    int px(int v) const {return int(std::lround(v*scale_));}
    void clear();
    void build();
    void button(int id,Box rect,const std::wstring& text,bool enabled=true);
    void drawButton(const DRAWITEMSTRUCT& item);
    void paint(HDC dc);
    int dividerAt(int x,int y) const;
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM);
};
}
