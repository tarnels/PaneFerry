#include "layout/bindings.h"
namespace ferry::layout {
namespace {
constexpr WORD modifiers[]={0,VK_SHIFT,VK_CONTROL,VK_MENU};
void display(HWND dlg,const Bindings& keys) {
    for(int i=0;i<int(Action::drag);++i) {
        auto k=keys[i];
        if(LOBYTE(k)>=VK_PRIOR && LOBYTE(k)<=VK_DOWN) k|=HOTKEYF_EXT<<8;
        SendDlgItemMessageW(dlg,501+i,HKM_SETHOTKEY,k,0);
    }
    for(int i=0;i<4;++i) if(keys.back()==modifiers[i])
        SendDlgItemMessageW(dlg,510,CB_SETCURSEL,i,0);
}
INT_PTR CALLBACK proc(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_INITDIALOG) {
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        for(auto label:{L"禁用",L"Shift",L"Ctrl",L"Alt"})
            SendDlgItemMessageW(dlg,510,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        display(dlg,*reinterpret_cast<Bindings*>(l));
        return TRUE;
    }
    if(msg!=WM_COMMAND) return FALSE;
    if(LOWORD(w)==511) {display(dlg,defaults);return TRUE;}
    if(LOWORD(w)==IDCANCEL) {EndDialog(dlg,IDCANCEL);return TRUE;}
    if(LOWORD(w)!=IDOK) return FALSE;
    Bindings keys{};
    for(int i=0;i<int(Action::drag);++i)
        keys[i]=WORD(SendDlgItemMessageW(dlg,501+i,HKM_GETHOTKEY,0,0))&0x7ff;
    auto index=SendDlgItemMessageW(dlg,510,CB_GETCURSEL,0,0);
    if(index>=0 && index<4) keys.back()=modifiers[index];
    if(!valid(keys)) {
        MessageBoxW(dlg,L"请使用带修饰键的组合键，避免重复或占用 Alt+Tab、Alt+`、Alt+F4。",L"快捷键冲突",MB_ICONWARNING);
    } else if(!saveBindings(keys)) MessageBoxW(dlg,L"无法保存布局快捷键。",L"PaneFerry",MB_ICONWARNING);
    else {
        *reinterpret_cast<Bindings*>(GetWindowLongPtrW(dlg,DWLP_USER))=keys;
        EndDialog(dlg,IDOK);
    }
    return TRUE;
}
}
bool configure(HWND owner,Bindings& keys) {
    INITCOMMONCONTROLSEX init{sizeof(init),ICC_HOTKEY_CLASS};
    InitCommonControlsEx(&init);
    return DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(450),owner,proc,reinterpret_cast<LPARAM>(&keys))==IDOK;
}
}
