#pragma once
#include "layout/geometry.h"
#include <windows.h>
#include <string>
#include <optional>

namespace ferry::layout {
struct Screen {
    HMONITOR handle{};
    Box bounds,work;
    std::wstring device;
    UINT dpi{96};
};
std::vector<Screen> screens();
int screenIndex(const std::vector<Screen>& list,HMONITOR monitor);
Box visibleBox(HWND h);
struct Ref {
    HWND h{};
    DWORD pid{},thread{};
    static Ref read(HWND h);
    bool alive() const;
    bool operator==(const Ref&) const = default;
};
struct Snapshot {
    Ref ref;
    Box box;
    WINDOWPLACEMENT saved{};
    static Snapshot read(HWND h);
    Box returnBox() const;
    void undo() const;
};
std::optional<Size> minimum(HWND h,UINT dpi);
struct MoveRequest {
    Snapshot before;
    Box dest;
    bool maximize{};
    bool corrected{};
    bool issue() const;
    bool matches() const;
};
std::optional<MoveRequest> command(HWND h,const std::vector<Screen>& displays,Action action);
bool position(HWND h,Box dest);
}
