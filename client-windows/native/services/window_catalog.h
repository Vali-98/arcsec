#pragma once
#include <string>
#include <vector>
#include <windows.h>

namespace arcsec
{
struct SwitchWindow
{
    HWND window = nullptr;
    DWORD process = 0;
    unsigned remote = 0;
    std::wstring app, title;
    std::string key() const;
};
std::vector<SwitchWindow> localWindows();
bool ownWindow(HWND window);
void activateWindow(const SwitchWindow &entry);
void closeWindow(const SwitchWindow &entry);
} // namespace arcsec
