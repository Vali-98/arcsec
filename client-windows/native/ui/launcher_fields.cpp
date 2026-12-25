#include "dark_choice.h"
#include "launcher.h"
#include "launcher_actions.h"
#include "platform/text.h"
#include "platform/monitor.h"
#include "session/frame_rate.h"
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
void Launcher::createFields()
{
    updateFieldFont();
    for (int id : {nameField, hostField, portField, resolutionField, bitrateField, fpsField, pairField})
    {
        bool combo = id == resolutionField || id == bitrateField || id == fpsField;
        auto field =
            CreateWindowExW(0, combo ? WC_COMBOBOXW : WC_EDITW, L"",
                            WS_CHILD | WS_TABSTOP |
                                (combo ? CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS | WS_VSCROLL
                                       : ES_AUTOHSCROLL) |
                                (id == pairField ? ES_NUMBER : 0),
                            0, 0, 10, 10, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                            GetModuleHandleW(nullptr), nullptr);
        SendMessageW(field, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        fields.emplace_back(id, field);
        if (combo)
            darkChoice(field);
        if (id == pairField)
            SendMessageW(field, EM_SETLIMITTEXT, 8, 0);
        if (id == nameField)
            SetWindowTextW(field, settings.name.c_str());
        if (id == hostField)
            SetWindowTextW(field, settings.stream.host.c_str());
        if (id == portField)
            SetWindowTextW(field, std::to_wstring(settings.stream.port).c_str());
        if (id == resolutionField)
        {
            for (auto value : {L"Match this monitor", L"Keep host resolution", L"1280 × 720", L"1920 × 1080",
                               L"2560 × 1440", L"3840 × 2160"})
                SendMessageW(field, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value));
            SendMessageW(field, CB_SETCURSEL, settings.stream.resolution, 0);
        }
        if (id == bitrateField)
        {
            auto values = bitrates();
            for (auto value : values)
            {
                auto text = std::to_wstring(value) + L" Mbps";
                SendMessageW(field, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
            }
            auto found = std::min_element(values.begin(), values.end(), [&](auto a, auto b) {
                return std::abs(static_cast<int>(a) - static_cast<int>(settings.stream.bitrate)) <
                       std::abs(static_cast<int>(b) - static_cast<int>(settings.stream.bitrate));
            });
            SendMessageW(field, CB_SETCURSEL, found - values.begin(), 0);
        }
    }
    refreshFrameRates(true);
    layout();
}
void Launcher::refreshFrameRates(bool force){
    if(!window)return;
    auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST);
    if(!force&&monitor==frameRateMonitor)return;
    auto found=std::find_if(fields.begin(),fields.end(),[](const auto& field){return field.first==fpsField;});
    if(found==fields.end())return;
    auto rate=monitorRefreshRate(window);auto values=frameRatesForMonitor(rate);
    frameRateMonitor=monitor;
    if(values==frameRates)return;
    auto field=found->second;unsigned preferred=settings.stream.frameRate;
    auto index=SendMessageW(field,CB_GETCURSEL,0,0);
    if(index>=0&&size_t(index)<frameRates.size())preferred=frameRates[size_t(index)];
    auto selected=frameRateForMonitor(preferred,rate);frameRates=std::move(values);
    SendMessageW(field,WM_SETREDRAW,FALSE,0);SendMessageW(field,CB_RESETCONTENT,0,0);
    for(auto value:frameRates){
        auto text=std::to_wstring(value)+L" FPS";
        if(std::find(streamFrameRates.begin(),streamFrameRates.end(),value)==streamFrameRates.end())text+=L" (Native)";
        SendMessageW(field,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
    }
    auto choice=std::find(frameRates.begin(),frameRates.end(),selected);
    SendMessageW(field,CB_SETCURSEL,choice-frameRates.begin(),0);
    SendMessageW(field,WM_SETREDRAW,TRUE,0);InvalidateRect(field,nullptr,FALSE);
}
void Launcher::showFields(bool visible)
{
    for (auto [id, field] : fields)
        ShowWindow(field, (id == pairField ? (pairing && !pageSettings && !pageDevelopment && !connected) : visible) ? SW_SHOWNA
                                                                                                 : SW_HIDE);
}
void Launcher::updateFieldFont()
{
    auto previous = font;
    font = CreateFontW(-MulDiv(14, static_cast<int>(dpi), 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
    for (auto [id, field] : fields)
    {
        SendMessageW(field, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if (id == resolutionField || id == bitrateField)
        {
            SendMessageW(field, CB_SETITEMHEIGHT, 0, MulDiv(30, dpi, 96));
            SendMessageW(field, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), MulDiv(30, dpi, 96));
        }
    }
    if (previous)
        DeleteObject(previous);
}
void Launcher::layout()
{
    if (!window)
        return;
    RECT area{};
    GetClientRect(window, &area);
    float scale = dpi / 96.f;
    width = area.right / scale;
    height = area.bottom / scale;
    if (target)
        target->Resize(D2D1::SizeU(std::max(1L, area.right), std::max(1L, area.bottom)));
    float x = rail + margin + 34, cardWidth = width - rail - margin * 2, y = 91 - scroll;
    for (auto [id, field] : fields)
    {
        Rect r;
        if (id == nameField)
            r = {x, y + 122, cardWidth - 68, 32};
        if (id == hostField)
            r = {x, y + 195, cardWidth - 212, 32};
        if (id == portField)
            r = {width - margin - 122, y + 195, 90, 32};
        if (id == resolutionField)
            r = {x - 12, y + 269, (cardWidth - 64) / 2, 200};
        if (id == bitrateField)
            r = {rail + margin + 32 + (cardWidth - 44) / 2, y + 269, (cardWidth - 64) / 2, 200};
        if (id == pairField)
            r = {x - 12, y + (advanced ? 496.f : 92.f) + 147, 184, 30};
        if(id==fpsField)r={x-12,y+342,220,200};
        SetWindowPos(field, nullptr, static_cast<int>(r.x * scale), static_cast<int>(r.y * scale),
                     static_cast<int>(r.w * scale), static_cast<int>(r.h * scale),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    showFields(advanced && !pageSettings && !pageDevelopment && !connected);
    InvalidateRect(window, nullptr, FALSE);
}
void Launcher::saveForm()
{
    refreshFrameRates(true);
    auto next = settings;
    for (auto [id, field] : fields)
    {
        auto text = windowText(field);
        if (id == nameField)
            next.name = text.empty() ? L"Mac" : text.substr(0, 64);
        if (id == hostField)
            next.stream.host = text;
        if (id == portField)
        {
            size_t length = 0;
            auto port = std::stoul(text, &length);
            if (port < 1 || port > 65535 || length != text.size())
                throw std::runtime_error("Enter a port between 1 and 65535");
            next.stream.port = port;
        }
        if (id == resolutionField)
            next.stream.resolution = static_cast<int>(SendMessageW(field, CB_GETCURSEL, 0, 0));
        if (id == bitrateField)
        {
            auto index = SendMessageW(field, CB_GETCURSEL, 0, 0);
            auto values = bitrates();
            if (index >= 0 && static_cast<size_t>(index) < values.size())
                next.stream.bitrate = values[index];
        }
        if(id==fpsField){auto index=SendMessageW(field,CB_GETCURSEL,0,0);if(index>=0&&size_t(index)<frameRates.size())next.stream.frameRate=frameRates[size_t(index)];}
    }
    if (!validHost(next.stream.host))
        throw std::runtime_error("Enter a valid host address");
    next.save();
    settings = std::move(next);
}

} // namespace arcsec
