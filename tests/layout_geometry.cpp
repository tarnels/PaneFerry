#include "layout/zones.h"
#include "layout/drop.h"
#include <cstdio>
using namespace ferry::layout;
#define CHECK(x) do {if(!(x)) {std::printf("failure at %d\n",__LINE__);return 1;}} while(0)
int main() {
    Box a{-1921,-40,0,1000},b{0,10,2560,1440};
    CHECK(!vertical(a,b));
    CHECK(vertical(b,{0,-1080,1920,0}));
    CHECK(half(a,Action::left).r==half(a,Action::right).l);
    CHECK(half(b,Action::bottom).t==half(b,Action::top).b);
    CHECK(remap(a,a,b)==b);
    CHECK(shiftedHalf({-2444,16,-1164,1406},{-2560,0,-1280,1390}));
    CHECK(shiftedHalf({-1400,16,-120,1406},{-1280,0,0,1390}));
    CHECK(!shiftedHalf({-1400,16,-120,1406},{-2560,0,-1280,1390}));
    CHECK(!shiftedHalf({10,10,800,600},{0,0,1280,1390}));
    auto p=half(a,Action::right);
    CHECK(closeTo(remap(remap(p,a,b),b,a),p));
    for(int i=0;i<8;++i) {
        auto s=preset(Pattern(i));
        auto boxes=zones(a,s);
        int total=0;
        for(auto c:boxes) {
            CHECK(c.valid());
            total+=c.width()*c.height();
            CHECK(hit(boxes,c.l,c.t)>=0);
        }
        CHECK(i==1 || total==a.width()*a.height());
    }
    Spec s=preset(Pattern::mainSide);
    Limits limits{};
    limits[1].w=400;limits[2].w=600;
    auto d=dividers(a,s,limits);
    CHECK(d.size()==2 && d[0].high==a.r-600);
    CHECK(adjust(s,a,d[0],1000) && zones(a,s)[1].width()==600);
    s.mirror=true;
    CHECK(zones(a,s)[1].l==a.l && dividers(a,s,limits)[0].low==a.l+600);
    CHECK(adjacent(zones(a,s),1,0,1)==2);
    CHECK(adjacent(zones(a,s),2,1,0)==0);
    limits[1].fixed=true;
    auto locked=dividers(a,s,limits);
    CHECK(locked[0].low==locked[0].high);
    Size fixed{800,600,true};
    CHECK(!fixed.fits({0,0,900,600}) && fixed.fits({0,0,800,600}));
    CHECK(dropAction(true,false,true,a,b,{1,1},{1,1})==Drop::swap);
    CHECK(dropAction(true,false,true,a,b,{1,1},{2600,300})==Drop::blocked);
    CHECK(dropAction(false,false,true,a,b,{1,1},{1,1})==Drop::replace);
    CHECK(dropAction(true,true,true,a,b,{1,1},{1,1})==Drop::none);
    CHECK(dropAction(false,false,false,a,b,{1,1},{1,1})==Drop::join);
    return 0;
}
