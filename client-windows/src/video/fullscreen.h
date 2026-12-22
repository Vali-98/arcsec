#pragma once
#include <windows.h>
class Fullscreen {
public:
    void toggle(HWND window) {
        if (!enabled) {
            placement.length=sizeof(placement); GetWindowPlacement(window,&placement);
            style=GetWindowLongPtrW(window,GWL_STYLE);
            MONITORINFO monitor{sizeof(monitor)}; GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
            SetWindowLongPtrW(window,GWL_STYLE,style & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(window,nullptr,monitor.rcMonitor.left,monitor.rcMonitor.top,monitor.rcMonitor.right-monitor.rcMonitor.left,monitor.rcMonitor.bottom-monitor.rcMonitor.top,SWP_NOZORDER|SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(window,GWL_STYLE,style); SetWindowPlacement(window,&placement);
            SetWindowPos(window,nullptr,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_FRAMECHANGED);
        }
        enabled=!enabled;
    }
private:
    bool enabled=false;
    LONG_PTR style=0;
    WINDOWPLACEMENT placement{};
};
