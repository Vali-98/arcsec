#pragma once
#include <windows.h>
namespace Messages {
constexpr UINT videoSize = WM_APP + 10;
constexpr UINT bitrate = WM_APP + 11;
constexpr UINT bitrateAccepted = WM_APP + 12;
constexpr UINT fullscreen = WM_APP + 13;
constexpr UINT cursorImage = WM_APP + 15;
constexpr UINT cursorMode = WM_APP + 17;
constexpr UINT shareTarget = WM_APP + 18;
constexpr UINT shareTargetSupported = WM_APP + 19;
constexpr UINT desktopDrag=WM_APP+20;
constexpr UINT dragGuard=WM_APP+21;
}
