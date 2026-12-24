#pragma once
#include <winsock2.h>
#include <windows.h>
#include <array>
#include "input_sender.h"
#include "local_modifiers.h"
#include "drag_guard.h"
class InputController {
public:
    InputController(HWND, InputSender&, bool swapCommandControl);
    ~InputController();
    bool handle(UINT message, WPARAM, LPARAM);
    void releaseAll();
    void setVideoSize(unsigned width, unsigned height) { videoWidth = width; videoHeight = height; shareTargetSent=false;sendShareTarget(); }
    bool ownsFocus() const;
    bool enabled=true;
private:
    static LRESULT CALLBACK keyboardHook(int, WPARAM, LPARAM);
    LRESULT keyboard(WPARAM, const KBDLLHOOKSTRUCT&, bool nextCalled = false, LRESULT nextResult = 0);
    bool move(POINT, bool clamp);
    void toggleImmersive();
    void activate();
    void deactivate();
    void releaseLocalModifiers();
    void sendShareTarget(bool visible=true);
    RECT shareTarget{};
    bool shareTargetSupported=false,shareTargetSent=false;
    std::array<uint32_t,4> lastShareTarget{};
    HWND window;
    HWND ownerRoot=nullptr;
    InputSender& sender;
    HHOOK hook = nullptr;
    bool immersive = false, swap = false;
    DragGuard dragGuard;
    unsigned buttons = 0;
    unsigned videoWidth = 1920, videoHeight = 1080;
    std::array<bool, 256> physical{};
    LocalModifiers localModifiers;
    std::array<bool, 512> forwarded{}, suppressed{};
    static InputController* active;
};
