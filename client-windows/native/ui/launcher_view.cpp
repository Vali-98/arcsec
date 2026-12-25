#include "dark_choice.h"
#include "launcher.h"
#include "launcher_actions.h"
#include "platform/text.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

namespace arcsec
{
using namespace launcher_detail;
void Launcher::button(Canvas &c, int id, std::wstring_view label, Rect rect, bool destructive)
{
    hits.push_back({id, rect, std::wstring(label)});
    c.box(rect,
          destructive ? (hovered == id ? 0x91424a : 0x79333b)
                      : (hovered == id ? theme::hover : theme::button),
          7);
    c.text(label, rect, 14, theme::text, true, DWRITE_TEXT_ALIGNMENT_CENTER);
}
void Launcher::checkbox(Canvas &c, int id, std::wstring_view label, bool checked, float x, float y)
{
    Rect hit{x, y, width - x - 65, 30};
    hits.push_back({id, hit, std::wstring(label)});
    c.box({x, y + 5, 19, 19}, hovered == id ? theme::hover : theme::button, 4);
    c.outline({x, y + 5, 19, 19}, theme::border, 4);
    if (checked)
    {
        c.line(x + 4, y + 14, x + 8, y + 18, theme::accent, 2);
        c.line(x + 8, y + 18, x + 15, y + 10, theme::accent, 2);
    }
    c.text(label, {x + 31, y, hit.w - 31, 30});
}
void Launcher::draw(Canvas &c, float w, float h)
{
    hits.clear();
    c.clear(theme::background);
    if (connected && !menu)
    {
        c.clear(0);
        float x = static_cast<float>(handleX) * std::max(0.f, w - 44),
              y = static_cast<float>(handleY) * std::max(0.f, h - 44);
        Rect handle{x, y, 44, 44};
        hits.push_back({menuHandle, handle, L"Open menu"});
        c.box(handle, 0x242b33, 22, hovered == menuHandle ? 1.f : .55f);
        c.logo({x + 5, y + 5, 34, 34});
        return;
    }
    c.box({0, 0, rail, h}, theme::rail);
    c.line(rail, 0, rail, h, 0x282c33);
    c.logo({11, 18, 54, 54});
    std::vector<std::pair<int, float>> navigation{{connectionNav,104.f},{settingsNav,h-72}};
#ifdef ARCSEC_DEVELOPMENT_UI
    navigation.emplace_back(developmentNav,h-132);
#endif
    for (auto [id, y] : navigation)
    {
        Rect r{14, y, 48, 48};
        hits.push_back({id, r, id == connectionNav ? L"Connection" : id==developmentNav ? L"Development" : L"Settings"});
        if ((id == connectionNav && !pageSettings && !pageDevelopment) || (id == settingsNav && pageSettings) || (id==developmentNav && pageDevelopment) || hovered == id)
            c.box(r, 0x253541, 9);
        c.icon(id == connectionNav ? L"computer" : id==developmentNav ? L"performance" : L"settings", {27, y + 13, 22, 22}, 0xb7c8db);
    }
    float x = rail + margin, right = w - margin, cardWidth = right - x;
    c.text(pageDevelopment ? L"Development" : pageSettings ? L"Settings" : L"Connection", {x, 25, cardWidth, 42}, 27, theme::text, true);
    if (!pageSettings && !pageDevelopment && !connected)
    {
        Rect refresh{x + 160, 34, 28, 28};
        hits.push_back({refreshConnection, refresh, L"Refresh connection"});
        if (hovered == refreshConnection)
            c.box(refresh, theme::hover, 6);
        c.icon(L"refresh", {refresh.x + 4, refresh.y + 4, 20, 20}, probing ? theme::muted : theme::text);
    }
    if (connected)
    {
        hits.push_back({closeMenu, {right - 30, 31, 30, 30}, L"Close menu"});
        c.box({right - 30, 31, 30, 30}, theme::button, 15);
        c.icon(L"close", {right - 25, 36, 20, 20}, theme::text);
    }
    float y = 91 - scroll;
#ifdef ARCSEC_DEVELOPMENT_UI
    if(pageDevelopment){c.pushClip({x,80,cardWidth,h-80});performanceView.draw(c,{x,y,cardWidth,h-y},connected||fixture);c.popClip();return;}
#endif
    if (pageSettings)
    {
        c.box({x, y, cardWidth, 138}, theme::surface, 12);
        c.text(L"Cursor", {x + 22, y + 14, 300, 32}, 18, theme::text, true);
        for (int i = 0; i < 3; i++)
        {
            Rect r{x + 22 + i * 90.f, y + 61, 90, 36};
            int id = cursorHost + i;
            hits.push_back({id, r, L"Cursor size"});
            c.box(r, settings.stream.cursorMode == static_cast<unsigned>(i) ? 0x394654 : theme::button, 5);
            c.text(i == 0   ? L"Host"
                   : i == 1 ? L"Client"
                            : L"Scaled",
                   r, 13, theme::text, false, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        c.text(L"Cursor display size", {x + 22, y + 103, cardWidth - 44, 24}, 12, theme::muted);
        y += 158;
        c.box({x, y, cardWidth, 146}, theme::surface, 12);
        c.text(L"Application", {x + 22, y + 14, 300, 32}, 18, theme::text, true);
        checkbox(c, backgroundOption, L"Keep running when window closes", settings.background, x + 22,
                 y + 56);
        checkbox(c, startupOption, L"Start at sign-in in the background", fixture ? false : startupEnabled(),
                 x + 22, y + 97);
        y += 166;
        c.box({x, y, cardWidth, 224}, theme::surface, 12);
        c.text(L"Integrations", {x + 22, y + 14, 300, 32}, 18, theme::text, true);
        checkbox(c, unifiedOption, L"Unified Windows and Mac Alt+Tab", settings.unifiedSwitcher, x + 22,
                 y + 53);
        button(c, layoutOption, settings.switcherList ? L"Alphabetical list" : L"Horizontal previews",
               {x + 53, y + 92, 240, 34});
        checkbox(c, dropsOption, L"Direct cross-system file and folder drops", settings.directDrops, x + 22,
                 y + 138);
        checkbox(c, toastsOption, L"Show transfer progress toasts", settings.transferToasts, x + 22, y + 180);
        y += 244;
        button(c, openLogs, L"Open logs", {x, y, 126, 38});
        c.text(L"Version 0.1.0 alpha", {x, y + 50, 300, 24}, 12, theme::muted);
        return;
    }
    float cardHeight = advanced && !connected ? 496.f : 92.f;
    c.box({x, y, cardWidth, cardHeight}, theme::surface, 12);
    if (!connected)
        hits.push_back({expand, {x + 12, y + 10, cardWidth - 170, 70}, L"Connection settings"});
    c.box({x + 22, y + 23, 46, 46}, 0x272e38, 10);
    c.icon(L"computer", {x + 31, y + 32, 28, 28}, 0xc2cedf);
    c.text(settings.name, {x + 84, y + 19, cardWidth - 270, 52}, 19, theme::text, true);
    if (!connected)
        c.icon(L"chevron", {right - 186, y + 34, 18, 18});
    if (connected)
        button(c, connectAction, L"Disconnect", {right - 152, y + 26, 130, 40}, true);
    else if (connecting)
        button(c, connectAction, L"Cancel", {right - 152, y + 26, 130, 40});
    else if (available)
        button(c, connectAction, L"Connect", {right - 152, y + 26, 130, 40});
    if (advanced && !connected)
    {
        c.text(L"PROFILE NAME", {x + 22, y + 93, cardWidth - 44, 22}, 11, theme::muted, true);
        c.box({x + 22, y + 120, cardWidth - 44, 36}, 0x121519, 6);
        c.text(L"IP ADDRESS", {x + 22, y + 166, cardWidth - 188, 22}, 11, theme::muted, true);
        c.text(L"PORT", {right - 132, y + 166, 110, 22}, 11, theme::muted, true);
        c.box({x + 22, y + 193, cardWidth - 188, 36}, 0x121519, 6);
        c.box({right - 132, y + 193, 110, 36}, 0x121519, 6);
        c.text(L"RESOLUTION", {x + 22, y + 240, (cardWidth - 64) / 2, 22}, 11, theme::muted, true);
        c.text(L"BITRATE", {x + 32 + (cardWidth - 44) / 2, y + 240, (cardWidth - 64) / 2, 22}, 11,
               theme::muted, true);
        if (fixture)
        {
            c.text(L"Mac", {x + 34, y + 120, cardWidth - 68, 36});
            c.text(L"Keep host resolution", {x + 22, y + 269, 280, 36});
            c.text(L"10 Mbps", {x + 32 + (cardWidth - 44) / 2, y + 269, 150, 36});
        }
        c.text(L"FRAME RATE",{x+22,y+315,cardWidth-44,22},11,theme::muted,true);
        if(fixture)c.text(L"90 FPS",{x+22,y+342,220,36});
        checkbox(c, fullscreenOption, L"Start fullscreen", settings.stream.fullscreen, x + 22, y + 404);
        checkbox(c, swapOption, L"Swap Command and Control", settings.stream.swap, x + 22, y + 446);
    }
    y += cardHeight + 20;
    if (pairing && !connected)
    {
        c.box({x, y, cardWidth, 178}, theme::surface, 12);
        c.text(L"Pair with Mac", {x + 18, y + 9, cardWidth - 36, 30}, 17, theme::text, true);
        c.text(L"Check the host fingerprint, then enter the code shown on the Mac.",
               {x + 18, y + 41, cardWidth - 36, 24}, 13, theme::muted);
        c.text(pairPin.substr(0, 32), {x + 18, y + 68, cardWidth - 36, 22}, 12, theme::muted);
        c.text(pairPin.substr(32), {x + 18, y + 88, cardWidth - 36, 22}, 12, theme::muted);
        c.box({x + 18, y + 125, 200, 34}, 0x121519, 6);
        button(c, pairAction, pairingBusy ? L"Pairing…" : L"Pair", {x + 234, y + 125, 92, 34});
        y += 198;
    }
    if (!errorMessage.empty())
    {
        c.box({x, y, cardWidth, 90}, 0x3a2026, 10);
        c.text(errorTitle, {x + 18, y + 10, cardWidth - 65, 28}, 15, theme::text, true);
        c.text(errorMessage, {x + 18, y + 40, cardWidth - 40, 36}, 13, 0xe5b8bd);
        hits.push_back({dismissError, {right - 40, y + 8, 28, 28}, L"Dismiss error"});
        c.icon(L"close", {right - 35, y + 13, 18, 18}, theme::text);
        y += 110;
    }
    if (connected)
    {
        c.box({x, y, cardWidth, 74}, theme::surface, 12);
        auto get = [&](const wchar_t *name) {
            return static_cast<unsigned>(reinterpret_cast<ULONG_PTR>(GetPropW(video, name)));
        };
        c.text(std::to_wstring(get(L"ArcsecWidth")) + L" × " + std::to_wstring(get(L"ArcsecHeight")),
               {x + 20, y + 18, 220, 32}, 16);
        c.text(std::to_wstring(get(L"ArcsecBitrate")) + L" Mbps", {x + 260, y + 18, 180, 32}, 16);
        c.text(std::to_wstring(get(L"ArcsecRTT")) + L" ms", {right - 170, y + 18, 150, 32}, 16);
    }
}

} // namespace arcsec
