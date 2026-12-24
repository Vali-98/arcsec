#include "input_controller.h"
#include "keyboard_map.h"
#include "shortcuts.h"
#include "drag_boundary.h"
#include "../video/viewport.h"
#include "../window_messages.h"
#include <windowsx.h>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
InputController* InputController::active = nullptr;
namespace {
constexpr ULONG_PTR releaseTag = 0x415243534B5550;
unsigned physicalKey(const KBDLLHOOKSTRUCT& event) {
    if (event.scanCode == 0x1d) return event.flags & LLKHF_EXTENDED ? VK_RCONTROL : VK_LCONTROL;
    if (event.scanCode == 0x2a) return VK_LSHIFT;
    if (event.scanCode == 0x36) return VK_RSHIFT;
    if (event.scanCode == 0x38) return event.flags & LLKHF_EXTENDED ? VK_RMENU : VK_LMENU;
    return event.vkCode & 255;
}
}
InputController::InputController(HWND hwnd, InputSender& output, bool swapKeys) : window(hwnd), sender(output), swap(swapKeys) {
    active = this;
    auto root=GetAncestor(window,GA_ROOT);if(root!=window)ownerRoot=root;
    if (ownsFocus()) activate();
    SetTimer(window, 2, 1000, nullptr);
    SetPropW(window, L"ArcsecInputReady", reinterpret_cast<HANDLE>(1));
}
InputController::~InputController() {
    KillTimer(window, 2);
    RemovePropW(window, L"ArcsecInputReady");
    deactivate();
    active = nullptr;
}
bool InputController::ownsFocus() const {
    if(!enabled||dragGuard.blocked)return false;
    auto root=GetAncestor(window,GA_ROOT);
    if(GetForegroundWindow()!=root)return false;
    if(root==window)return true;
    GUITHREADINFO info{};info.cbSize=sizeof(info);
    return GetGUIThreadInfo(0,&info) && (info.hwndFocus==window || IsChild(window,info.hwndFocus));
}
void InputController::activate() {
    if(!enabled)return;
    if (hook) return;
    physical.fill(false); suppressed.fill(false);
    for(auto key:{VK_LCONTROL,VK_RCONTROL,VK_LSHIFT,VK_RSHIFT,VK_LMENU,VK_RMENU,VK_LWIN,VK_RWIN})physical[key]=(GetAsyncKeyState(key)&0x8000)!=0;
    hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardHook, GetModuleHandle(nullptr), 0);
    if (!hook) { PostMessage(window, WM_CLOSE, 0, 0); return; }
    SetPropW(window,L"ArcsecKeyboardHook",hook);
    releaseLocalModifiers();
    sendShareTarget();
}
void InputController::releaseLocalModifiers() {
    INPUT events[8]{}; unsigned count = 0;
    for (auto key : localModifiers.takeReleases()) {
        auto& event = events[count++]; event.type = INPUT_KEYBOARD;
        event.ki.wVk = static_cast<WORD>(key); event.ki.dwFlags = KEYEVENTF_KEYUP;
        if (key == VK_RCONTROL || key == VK_RMENU || key == VK_LWIN || key == VK_RWIN) event.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        event.ki.dwExtraInfo = releaseTag;
    }
    if (count) SendInput(count, events, sizeof(INPUT));
}
void InputController::deactivate() {
    sendShareTarget(false);
    releaseAll();
    releaseLocalModifiers();
    if (hook) { UnhookWindowsHookEx(hook); hook = nullptr; }
    RemovePropW(window,L"ArcsecKeyboardHook");
    physical.fill(false); suppressed.fill(false);
}
void InputController::releaseAll() {
    sender.post({InputKind::reset}); forwarded.fill(false);
    buttons = 0;
    if (GetCapture() == window) ReleaseCapture();
}
void InputController::toggleImmersive() {
    releaseAll(); immersive = !immersive;
    releaseLocalModifiers();
    if (immersive) SetPropW(window, L"ArcsecImmersive", reinterpret_cast<HANDLE>(1));
    else RemovePropW(window, L"ArcsecImmersive");
    SetWindowTextW(window, immersive ? L"Arcsec | keyboard IMMERSIVE | Ctrl+Shift+I to release | Ctrl+Alt+` to disconnect" : L"Arcsec | keyboard normal | Ctrl+Shift+I for immersive input");
    std::printf("Keyboard immersive mode: %s\n", immersive ? "ON" : "OFF"); fflush(stdout);
}
LRESULT CALLBACK InputController::keyboardHook(int code, WPARAM message, LPARAM value) {
    if (code == HC_ACTION && reinterpret_cast<KBDLLHOOKSTRUCT*>(value)->dwExtraInfo == releaseTag)
        return CallNextHookEx(nullptr, code, message, value);
    if (code == HC_ACTION && active && active->ownsFocus() && GetPropW(active->window,L"ArcsecUnifiedSwitcher")) {
        // Focus changes can install this hook ahead of the launcher hook.
        // Consult the unified switcher before forwarding anything to the Mac.
        const auto next=CallNextHookEx(nullptr,code,message,value);
        if(next)return next;
        return active->keyboard(message,*reinterpret_cast<KBDLLHOOKSTRUCT*>(value),true,next);
    }
    if (code == HC_ACTION && active && active->ownsFocus())
        return active->keyboard(message, *reinterpret_cast<KBDLLHOOKSTRUCT*>(value));
    return CallNextHookEx(nullptr, code, message, value);
}
LRESULT InputController::keyboard(WPARAM message, const KBDLLHOOKSTRUCT& event, bool nextCalled, LRESULT nextResult) {
    const bool down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
    const bool extended = (event.flags & LLKHF_EXTENDED) != 0;
    const auto index = (event.scanCode & 255) | (extended ? 256 : 0);
    const auto vk = physicalKey(event);
    physical[vk] = down;
    const bool ctrl = physical[VK_LCONTROL] || physical[VK_RCONTROL];
    const bool shift = physical[VK_LSHIFT] || physical[VK_RSHIFT];
    const bool alt = physical[VK_LMENU] || physical[VK_RMENU];
    const bool win = physical[VK_LWIN] || physical[VK_RWIN];
    if (suppressed[index]) { if (!down) suppressed[index] = false; return 1; }
    const auto shortcut=localShortcut(event.vkCode,event.scanCode,ctrl,shift,alt,win);
    if (down && shortcut==LocalShortcut::fullscreen) {
        suppressed[index]=true; releaseAll(); PostMessage(window,Messages::fullscreen,0,0); return 1;
    }
    if (down && (shortcut==LocalShortcut::immersive || shortcut==LocalShortcut::disconnect)) {
        suppressed[index] = true;
        if (shortcut==LocalShortcut::immersive) toggleImmersive();
        else { releaseAll(); PostMessage(window, WM_CLOSE, 0, 0); }
        return 1;
    }
    // Outside immersive mode, Windows system chords stay local. Never send
    // their trailing letters as unmodified text to the Mac.
    const bool localChord = !immersive && (win || event.vkCode == VK_LWIN || event.vkCode == VK_RWIN ||
        (alt && (event.vkCode == VK_TAB || event.vkCode == VK_F4 || event.vkCode == VK_SPACE || event.vkCode == VK_ESCAPE)) ||
        (ctrl && event.vkCode == VK_ESCAPE));
    if (localChord) { releaseAll(); localModifiers.passed(vk,down); return nextCalled ? nextResult:CallNextHookEx(hook, HC_ACTION, message, reinterpret_cast<LPARAM>(&event)); }
    auto key = macKey(event.scanCode, extended, swap);
    if (key) {
        if (down || forwarded[index]) sender.post({InputKind::key, *key, down ? 1u : 0u, down && forwarded[index] ? 1u : 0u});
        forwarded[index] = down;
    }
    if (immersive) return 1;
    localModifiers.passed(vk,down);
    return nextCalled ? nextResult:CallNextHookEx(hook, HC_ACTION, message, reinterpret_cast<LPARAM>(&event));
}
bool InputController::move(POINT point, bool clamp) {
    RECT area{}; GetClientRect(window, &area);
    auto rect = videoViewport(area.right, area.bottom, videoWidth, videoHeight);
    if (rect.right - rect.left < 2 || rect.bottom - rect.top < 2) return false;
    if((buttons&1)&&outsideDragBoundary(area,point,dragBottomPadding(window))&&dragGuard.crossBoundary()){deactivate();return false;}
    if (!clamp && !PtInRect(&rect, point)) return false;
    auto x = std::clamp(point.x, rect.left, rect.right - 1);
    auto y = std::clamp(point.y, rect.top, rect.bottom - 1);
    sender.post({InputKind::move, static_cast<uint32_t>((int64_t(x)-rect.left)*65535/(rect.right-rect.left-1)),
        static_cast<uint32_t>((int64_t(y)-rect.top)*65535/(rect.bottom-rect.top-1))});
    return true;
}
void InputController::sendShareTarget(bool visible) {
    if(!shareTargetSupported)return;
    std::array<uint32_t,4> target{};
    RECT client{},intersection{};GetClientRect(window,&client);
    auto viewport=videoViewport(client.right,client.bottom,videoWidth,videoHeight);
    if(visible && ownsFocus() && IntersectRect(&intersection,&shareTarget,&viewport) && viewport.right-viewport.left>1 && viewport.bottom-viewport.top>1) {
        auto x=[&](LONG value){return static_cast<uint32_t>(std::clamp(int64_t(value-viewport.left)*65535/(viewport.right-viewport.left-1),int64_t(0),int64_t(65535)));};
        auto y=[&](LONG value){return static_cast<uint32_t>(std::clamp(int64_t(value-viewport.top)*65535/(viewport.bottom-viewport.top-1),int64_t(0),int64_t(65535)));};
        target={x(intersection.left),y(intersection.top),x(intersection.right),y(intersection.bottom)};
        if(target[0]>=target[2]||target[1]>=target[3])target={};
    }
    if(!shareTargetSent||target!=lastShareTarget){sender.post({InputKind::shareTarget,target[0],target[1],target[2],target[3]});lastShareTarget=target;shareTargetSent=true;}
}
bool InputController::handle(UINT message, WPARAM w, LPARAM l) {
    if(message==Messages::dragGuard){
        bool wasBlocked=dragGuard.blocked;
        dragGuard.update(static_cast<unsigned>(w),static_cast<uint64_t>(l));
        if(dragGuard.blocked&&!wasBlocked)deactivate();
        else if(wasBlocked&&!dragGuard.blocked&&ownsFocus())activate();
        return true;
    }
    if(message==Messages::shareTargetSupported){shareTargetSupported=w!=0;shareTargetSent=false;sendShareTarget();return true;}
    if(message==Messages::shareTarget){shareTarget={LONG(LOWORD(w)),LONG(HIWORD(w)),LONG(LOWORD(w)+LOWORD(l)),LONG(HIWORD(w)+HIWORD(l))};sendShareTarget();return true;}
    if(message==WM_SIZE){sendShareTarget();return false;}
    if(message==WM_APP+14){enabled=w==0;if(!enabled)deactivate();else if(ownsFocus())activate();return true;}
    if(message==WM_SETCURSOR && LOWORD(l)==HTCLIENT && ownsFocus()) {
        POINT point{}; GetCursorPos(&point); ScreenToClient(window,&point);
        RECT area{}; GetClientRect(window,&area);
        auto rect=videoViewport(area.right,area.bottom,videoWidth,videoHeight);
        if(PtInRect(&rect,point)){SetCursor(static_cast<HCURSOR>(GetPropW(window,L"ArcsecCursor"))); return true;}
    }
    if (message == WM_SETFOCUS || (message == WM_ACTIVATEAPP && w) || (message == WM_ACTIVATE && LOWORD(w) != WA_INACTIVE)) {
        if (ownsFocus()) activate();
        return false;
    }
    if (message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && !w) || message == WM_CANCELMODE) { deactivate(); SetCursor(LoadCursor(nullptr,IDC_ARROW)); return false; }
    if (message == WM_CAPTURECHANGED && buttons) { releaseAll(); return false; }
    if (message == WM_TIMER && w == 2) {
        if(ownerRoot&&!IsWindow(ownerRoot)){releaseAll();PostMessage(window,WM_CLOSE,0,0);return true;}
        // Losing the desktop (lock screen/UAC) must not leave held keys remote.
        if (!ownsFocus()) { if (hook) deactivate(); }
        else if (!hook) activate();
        return true;
    }
    if (!ownsFocus()) return false;
    if (!hook) activate();
    POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    if (message == WM_MOUSEMOVE) { move(point, buttons != 0); return true; }
    if (message == WM_MOUSEWHEEL || message == WM_MOUSEHWHEEL) {
        ScreenToClient(window, &point);
        if (move(point, false)) {
            const int delta = GET_WHEEL_DELTA_WPARAM(w);
            sender.post({InputKind::scroll, static_cast<uint32_t>(message == WM_MOUSEWHEEL ? delta : 0),
                static_cast<uint32_t>(message == WM_MOUSEHWHEEL ? -delta : 0)});
        }
        return true;
    }
    unsigned button; bool down;
    switch (message) {
    case WM_LBUTTONDOWN: button = 0; down = true; break;
    case WM_LBUTTONUP: button = 0; down = false; break;
    case WM_RBUTTONDOWN: button = 1; down = true; break;
    case WM_RBUTTONUP: button = 1; down = false; break;
    case WM_MBUTTONDOWN: button = 2; down = true; break;
    case WM_MBUTTONUP: button = 2; down = false; break;
    case WM_XBUTTONDOWN: button = GET_XBUTTON_WPARAM(w) == XBUTTON1 ? 3 : 4; down = true; break;
    case WM_XBUTTONUP: button = GET_XBUTTON_WPARAM(w) == XBUTTON1 ? 3 : 4; down = false; break;
    default: return false;
    }
    if (down) {
        if (!move(point, false)) return true;
        buttons |= 1u << button; SetCapture(window);
    } else {
        if (!(buttons & (1u << button))) return true;
        move(point, true);if(dragGuard.blocked)return true;buttons &= ~(1u << button);
    }
    sender.post({InputKind::button, button, down ? 1u : 0u});
    if (!buttons && GetCapture() == window) ReleaseCapture();
    return true;
}
