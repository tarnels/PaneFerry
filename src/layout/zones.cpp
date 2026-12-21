#include "layout/zones.h"
#include <limits>
namespace ferry::layout {
Spec preset(Pattern p) {
    Spec s{p};
    if(p==Pattern::wide || p==Pattern::mainSide) s.x=2./3;
    if(p==Pattern::thirds) s.x=1./3;
    return s;
}
std::vector<Box> zones(Box a,const Spec& s) {
    int l=a.l,t=a.t,r=a.r,b=a.b;
    int x=l+int(std::lround(s.x*a.width())),y=t+int(std::lround(s.y*a.height()));
    int z=l+int(std::lround(s.second*a.width()));
    int dx=a.width()/10,dy=a.height()/10;
    std::vector<Box> boxes;
    switch(s.pattern) {
    case Pattern::full:return {a};
    case Pattern::center:return {{l+dx,t+dy,r-dx,b-dy}};
    case Pattern::split:case Pattern::wide:boxes={{l,t,x,b},{x,t,r,b}};break;
    case Pattern::rows:return {{l,t,r,y},{l,y,r,b}};
    case Pattern::mainSide:boxes={{l,t,x,b},{x,t,r,y},{x,y,r,b}};break;
    case Pattern::thirds:return {{l,t,x,b},{x,t,z,b},{z,t,r,b}};
    case Pattern::grid:return {{l,t,x,y},{x,t,r,y},{l,y,x,b},{x,y,r,b}};
    }
    if(s.mirror) for(auto& v:boxes) v={l+r-v.r,v.t,l+r-v.l,v.b};
    return boxes;
}
bool Divider::hit(int x,int y,int pad) const {
    if(axis==1) std::swap(x,y);
    return std::abs(value-x)<=pad && y>=start && y<=end;
}
std::vector<Divider> dividers(Box a,const Spec& s,const Limits& limits) {
    auto cells=zones(a,s);
    std::vector<Divider> out;
    if(cells.size()<2) return out;
    auto boundary=[&](int axis,int value) {
        bool horizontal=axis==1;
        Divider d{axis,value,horizontal?a.r:a.b,horizontal?a.l:a.t,horizontal?a.t:a.l,horizontal?a.b:a.r};
        for(size_t i=0;i<cells.size();++i) {
            auto c=cells[i];
            int min=horizontal?limits[i].h:limits[i].w;
            if(horizontal) c={c.t,c.l,c.b,c.r};
            if(c.l!=value && c.r!=value) continue;
            d.start=std::min(d.start,c.t);d.end=std::max(d.end,c.b);
            if(limits[i].fixed) {
                d.low=std::max(d.low,value);
                d.high=std::min(d.high,value);
            }
            if(c.r==value) d.low=std::max(d.low,c.l+min);
            if(c.l==value) d.high=std::min(d.high,c.r-min);
        }
        out.push_back(d);
    };
    if(s.pattern!=Pattern::rows) boundary(0,s.mirror?cells[0].l:cells[0].r);
    if(s.pattern==Pattern::thirds) boundary(2,cells[1].r);
    if(s.pattern==Pattern::rows || s.pattern==Pattern::mainSide || s.pattern==Pattern::grid)
        boundary(1,cells[s.pattern==Pattern::mainSide?1:0].b);
    return out;
}
bool adjust(Spec& s,Box a,const Divider& d,int value) {
    if(d.low>d.high || !a.valid()) return false;
    value=std::clamp(value,d.low,d.high);
    if(d.axis==1) s.y=double(value-a.t)/a.height();
    else if(d.axis==2) s.second=double(value-a.l)/a.width();
    else s.x=double(s.mirror?a.r-value:value-a.l)/a.width();
    return true;
}
int hit(const std::vector<Box>& boxes,int x,int y) {
    for(int i=0;i<int(boxes.size());++i) if(boxes[i].contains(x,y)) return i;
    return -1;
}
int adjacent(const std::vector<Box>& boxes,int index,int dx,int dy) {
    auto a=boxes.at(index);
    int best=index;
    double score=std::numeric_limits<double>::max();
    for(int i=0;i<int(boxes.size());++i) {
        auto b=boxes[i];
        if((dx<0 && b.r>a.l) || (dx>0 && b.l<a.r) || (dy<0 && b.b>a.t) || (dy>0 && b.t<a.b)) continue;
        double distance=std::hypot(double(b.l+b.r-a.l-a.r),double(b.t+b.b-a.t-a.b));
        if(distance<score) {score=distance;best=i;}
    }
    return best;
}
}
