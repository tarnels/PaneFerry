#pragma once
#include <algorithm>
#include <cmath>
#include <array>
#include <vector>

namespace ferry::layout {
struct Box {
    int l{},t{},r{},b{};
    int width() const {return r-l;}
    int height() const {return b-t;}
    bool contains(int x,int y) const {return x>=l && x<r && y>=t && y<b;}
    bool valid() const {return r>l && b>t;}
    bool operator==(const Box&) const = default;
};
inline bool closeTo(Box a,Box b,int tolerance=1) {
    return std::abs(a.l-b.l)<=tolerance && std::abs(a.t-b.t)<=tolerance &&
           std::abs(a.r-b.r)<=tolerance && std::abs(a.b-b.b)<=tolerance;
}
inline bool vertical(Box a,Box b) {
    return std::abs(a.t+a.b-b.t-b.b)>std::abs(a.l+a.r-b.l-b.r);
}
inline Box remap(Box item,Box from,Box to) {
    if(!from.valid() || !to.valid()) return {};
    auto x=[&](int p){return to.l+int(std::lround(double(p-from.l)*to.width()/from.width()));};
    auto y=[&](int p){return to.t+int(std::lround(double(p-from.t)*to.height()/from.height()));};
    return {x(item.l),y(item.t),x(item.r),y(item.b)};
}
enum class Action {previous,next,left,right,top,bottom,maximize,restore,panel,drag,count};
inline Box half(Box area,Action direction) {
    int x=area.l+area.width()/2,y=area.t+area.height()/2;
    switch(direction) {
    case Action::left: area.r=x; break;
    case Action::right: area.l=x; break;
    case Action::top: area.b=y; break;
    case Action::bottom: area.t=y; break;
    default:return {};
    }
    return area;
}
struct Size {
    int w{1},h{1};
    bool fixed{};
    bool fits(Box b) const {
        return fixed?(std::abs(b.width()-w)<=1 && std::abs(b.height()-h)<=1):(b.width()>=w && b.height()>=h);
    }
};
}
