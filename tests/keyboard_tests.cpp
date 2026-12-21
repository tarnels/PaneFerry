#include "input/keyboard.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>

namespace {
using namespace ferry;
constexpr UINT_PTR timerId=123;
constexpr UINT runTask=WM_APP+90;
HANDLE completed{};
DWORD workerId{};
std::vector<HHOOK> liveHooks;
HOOKPROC callback{};
unsigned attempts{};
bool allowInstall=true;
bool physicalDown[256]{};
std::vector<WPARAM> messages;
HHOOK WINAPI install(int,HOOKPROC proc,HINSTANCE,DWORD) {
    ++attempts;
    if(!allowInstall) return nullptr;
    callback=proc;
    workerId=GetCurrentThreadId();
    auto hook=reinterpret_cast<HHOOK>(static_cast<UINT_PTR>(attempts));
    liveHooks.push_back(hook);
    return hook;
}
BOOL WINAPI removeHook(HHOOK hook) {
    return std::erase(liveHooks,hook)!=0;
}
UINT_PTR WINAPI createCheckTimer(HWND,UINT_PTR,UINT,TIMERPROC) { return timerId; }
BOOL WINAPI destroyCheckTimer(HWND,UINT_PTR) { return TRUE; }
SHORT WINAPI keyState(int vk) { return physicalDown[vk]?static_cast<SHORT>(0x8000):0; }
BOOL WINAPI recordMessage(HWND,UINT,WPARAM w,LPARAM) { messages.push_back(w); return TRUE; }
LRESULT WINAPI nextHook(HHOOK,int,WPARAM,LPARAM) { return 0; }
UINT WINAPI maskRelease(UINT count,LPINPUT,int) { return count; }
HWND WINAPI foreground() { return reinterpret_cast<HWND>(UINT_PTR{1}); }
LRESULT WINAPI dispatch(const MSG* msg) {
    if(msg->message==runTask) {
        (*reinterpret_cast<const std::function<void()>*>(msg->lParam))();
        SetEvent(completed);
    }
    return 0;
}
void onWorker(const std::function<void()>& task) {
    if(!PostThreadMessageW(workerId,runTask,0,reinterpret_cast<LPARAM>(&task)) ||
       WaitForSingleObject(completed,5000)!=WAIT_OBJECT_0) std::exit(2);
}
void checkTimer() {
    if(!PostThreadMessageW(workerId,WM_TIMER,timerId,0)) std::exit(2);
    onWorker([]{});
}
LRESULT key(DWORD vk,bool up=false) {
    LRESULT result{};
    onWorker([&] {
        KBDLLHOOKSTRUCT event{};
        event.vkCode=vk;
        event.time=GetTickCount();
        event.flags=(physicalDown[VK_LMENU]?LLKHF_ALTDOWN:0) | (up?LLKHF_UP:0);
        if(!liveHooks.empty()) result=callback(HC_ACTION,up?WM_KEYUP:WM_KEYDOWN,reinterpret_cast<LPARAM>(&event));
        physicalDown[vk]=!up;
    });
    return result;
}
bool lastKey(Key expected) {
    return !messages.empty() && LOWORD(messages.back())==static_cast<WORD>(expected);
}
}

// Exercise the production hook thread and its message queue with a simulated keyboard.
#define SetWindowsHookExW install
#define UnhookWindowsHookEx removeHook
#define SetTimer createCheckTimer
#define KillTimer destroyCheckTimer
#define GetAsyncKeyState keyState
#define DispatchMessageW dispatch
#define PostMessageW recordMessage
#define CallNextHookEx nextHook
#define SendInput maskRelease
#define GetForegroundWindow foreground
#include "../src/input/keyboard.cpp"

int main() {
    using namespace ferry;
    int failures=0;
    auto check=[&](bool ok,const char* name) { if(!ok) {std::fprintf(stderr,"%s\n",name); ++failures;} };
    completed=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    Keyboard keyboard;
    if(!completed || !keyboard.start(nullptr)) return 2;
    keyboard.hasWindows=true;
    keyboard.ready=true;
    key(VK_LMENU); key(VK_TAB);
    check(lastKey(Key::next),"first Alt+Tab starts a gesture");
    const WORD first=messages.empty()?0:HIWORD(messages.back());
    checkTimer();
    check(attempts==1,"a callback in the last interval keeps the current hook");
    allowInstall=false;
    checkTimer();
    check(attempts==2 && liveHooks.size()==1,"a failed renewal preserves the working hook");
    allowInstall=true;
    checkTimer();
    check(attempts==3 && liveHooks.size()==1 && messages.size()==1,"renewal keeps one hook and the held gesture alive");

    liveHooks.clear(); // Windows can remove the hook without notifying the worker.
    key(VK_TAB,true); key(VK_LMENU,true);
    allowInstall=false;
    checkTimer();
    check(liveHooks.empty() && attempts==4,"first recovery attempt can fail");
    allowInstall=true;
    checkTimer();
    check(liveHooks.size()==1 && attempts==5 && lastKey(Key::cancel),"retry restores capture and cancels the missed release");
    const auto canceled=messages.size();
    check(key(VK_TAB)==0 && key(VK_TAB,true)==0 && messages.size()==canceled,
          "ordinary Tab passes after a lost modifier release");
    keyboard.mode=SwitchMode::alwaysPin;
    key(VK_LMENU); key(VK_TAB); key(VK_TAB,true); key(VK_LMENU,true);
    check(lastKey(Key::pin) && HIWORD(messages.back())!=first,"the next Alt+Tab starts a fresh gesture");
    const WORD pinned=messages.empty()?0:HIWORD(messages.back());
    checkTimer(); checkTimer();
    key(VK_TAB);
    check(lastKey(Key::next) && HIWORD(messages.back())==pinned,"a pinned panel survives an idle interval");
    key(VK_TAB,true); key(VK_ESCAPE); key(VK_ESCAPE,true);
    key(VK_LMENU); key(VK_TAB); key(VK_TAB,true);
    check(lastKey(Key::next),"a fresh gesture starts after dismissing a pinned panel");
    if(!messages.empty()) keyboard.dismiss(HIWORD(messages.back()));
    onWorker([] {physicalDown[VK_LMENU]=false;}); // The UI ended the capture and the Alt release was missed.
    const auto dismissed=messages.size();
    check(key(VK_TAB)==0 && key(VK_TAB,true)==0 && messages.size()==dismissed,
          "a dismissed capture passes ordinary Tab on the next keydown");
    keyboard.stop();
    check(liveHooks.empty(),"stopping unregisters the most recent hook");
    allowInstall=false;
    check(!keyboard.start(nullptr),"failed startup returns control");
    allowInstall=true;
    check(keyboard.start(nullptr),"startup can retry after installation failure");
    keyboard.ready=true;
    keyboard.mode=SwitchMode::onRelease;
    auto chord=[&](DWORD modifier,DWORD button) {
        key(modifier);
        auto down=key(button);
        auto up=key(button,true);
        key(modifier,true);
        return down==1 && up==1;
    };
    keyboard.hasWindows=false;
    check(!chord(VK_LMENU,VK_TAB),"empty desktop passes Alt+Tab");
    keyboard.hasWindows=true;
    check(!chord(VK_LMENU,VK_OEM_3),"single application window passes Alt+backtick");
    check(chord(VK_LMENU,VK_TAB) && lastKey(Key::release),"capture Alt+Tab with one foreground window");
    check(!chord(VK_LWIN,VK_TAB),"disabled Win+Tab stays with Windows");
    keyboard.shortcuts=altTab|sameApp|winTab;
    check(chord(VK_LWIN,VK_TAB) && lastKey(Key::pin),"capture enabled Win+Tab with one foreground window");
    keyboard.stop();
    CloseHandle(completed);
    std::puts(failures?"FAIL keyboard recovery":"PASS keyboard recovery");
    return failures?1:0;
}
