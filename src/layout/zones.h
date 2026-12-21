#pragma once
#include "layout/geometry.h"

namespace ferry::layout {
enum class Pattern {full,center,split,wide,rows,mainSide,thirds,grid};
struct Spec {
    Pattern pattern{Pattern::split};
    double x{.5},y{.5},second{2./3};
    bool mirror{};
    bool operator==(const Spec&) const = default;
};
Spec preset(Pattern p);
using Limits=std::array<Size,4>;
struct Divider {
    int axis; // 0 = x, 1 = y, 2 = second x boundary
    int value,start,end;
    int low,high;
    bool hit(int x,int y,int pad) const;
};
std::vector<Box> zones(Box area,const Spec& s);
std::vector<Divider> dividers(Box area,const Spec& s,const Limits& limits={});
bool adjust(Spec& s,Box area,const Divider& d,int value);
int hit(const std::vector<Box>& boxes,int x,int y);
int adjacent(const std::vector<Box>& boxes,int index,int dx,int dy);
}
