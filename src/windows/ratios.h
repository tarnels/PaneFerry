#pragma once
#include "windows/placement.h"
#include "layout/zones.h"

namespace ferry::layout {
std::wstring displayKey(const std::wstring& device);
Spec loadSpec(HKEY root,const std::wstring& key,Pattern p);
bool saveSpec(HKEY root,const std::wstring& key,const Spec& spec);
}
