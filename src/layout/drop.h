#pragma once
#include "layout/geometry.h"

namespace ferry::layout {
enum class Drop {none,join,swap,replace,blocked};
// Used only in conjunction with an exactly aligned opposite window. An
// out-of-context move notification may arrive one pointer delta late.
inline bool shiftedHalf(Box start,Box cell) {
    return std::abs(start.width()-cell.width())<=2 && std::abs(start.height()-cell.height())<=2 &&
           std::abs(start.l-cell.l)<=cell.width()/4 && std::abs(start.t-cell.t)<=cell.height()/4;
}
inline Drop dropAction(bool member,bool sameSlot,bool occupied,Box target,Box returnTo,
                       Size sourceMin,Size otherMin) {
    if(sameSlot) return Drop::none;
    if(!sourceMin.fits(target) || (occupied && !otherMin.fits(returnTo))) return Drop::blocked;
    if(!occupied) return Drop::join;
    return member?Drop::swap:Drop::replace;
}
}
