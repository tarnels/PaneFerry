#pragma once
#include "layout/geometry.h"
#include <windows.h>
#include <commctrl.h>

namespace ferry::layout {
constexpr UINT LayoutCommand=WM_APP+32, LayoutKey=WM_APP+33, LayoutArm=WM_APP+34;
constexpr int count=int(Action::count);
using Bindings=std::array<WORD,count>;
constexpr WORD chord(int vk,int mods) {return WORD(vk|(mods<<8));}
constexpr WORD altShift=HOTKEYF_ALT|HOTKEYF_SHIFT;
constexpr Bindings defaults{
    chord(VK_LEFT,HOTKEYF_ALT),chord(VK_RIGHT,HOTKEYF_ALT),
    chord(VK_LEFT,altShift),chord(VK_RIGHT,altShift),chord(VK_UP,altShift),chord(VK_DOWN,altShift),
    chord(VK_UP,HOTKEYF_ALT),chord(VK_DOWN,HOTKEYF_ALT),chord('Z',HOTKEYF_ALT),VK_SHIFT
};
inline bool valid(const Bindings& keys) {
    for(int i=0;i<count;++i) {
        WORD k=keys[i];
        if(!k) continue;
        if(i==int(Action::drag)) return k==VK_SHIFT || k==VK_CONTROL || k==VK_MENU;
        int vk=LOBYTE(k),mods=HIBYTE(k);
        if(!vk || !mods || (mods&~7) || vk==VK_SHIFT || vk==VK_CONTROL || vk==VK_MENU ||
           vk==VK_LWIN || vk==VK_RWIN || ((vk==VK_TAB || vk==VK_OEM_3 || vk==VK_F4) && (mods&HOTKEYF_ALT))) return false;
        if(std::find(keys.begin(),keys.begin()+i,k)!=keys.begin()+i) return false;
    }
    return true;
}
inline constexpr wchar_t settingsKey[]=L"Software\\PaneFerry\\Layout";
inline Bindings bindings(HKEY root=HKEY_CURRENT_USER) {
    Bindings keys{};
    DWORD n=sizeof(keys);
    if(RegGetValueW(root,settingsKey,L"BindingsV1",RRF_RT_REG_BINARY,nullptr,&keys,&n)!=ERROR_SUCCESS ||
        n!=sizeof(keys) || !valid(keys)) return defaults;
    return keys;
}
inline bool saveBindings(const Bindings& keys,HKEY root=HKEY_CURRENT_USER) {
    return valid(keys) && RegSetKeyValueW(root,settingsKey,L"BindingsV1",REG_BINARY,&keys,sizeof(keys))==ERROR_SUCCESS;
}
bool configure(HWND owner,Bindings& keys);
}
