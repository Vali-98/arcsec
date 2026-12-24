#pragma once
#include <windows.h>
#include <shellapi.h>

namespace arcsec
{
class Tray
{
  public:
    static constexpr UINT callback = WM_APP + 42, openCommand = 40001, quitCommand = 40002;
    ~Tray();
    void attach(HWND window);
    void restore();
    void menu();
    bool message(UINT message, WPARAM w, LPARAM l);

  private:
    NOTIFYICONDATAW icon{};
    UINT taskbarCreated = 0;
};
} // namespace arcsec
