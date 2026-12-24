#include "window_catalog.h"
#include "platform/text.h"
#include <dwmapi.h>
#include <filesystem>
#include <stdexcept>

namespace arcsec
{
std::string SwitchWindow::key() const
{
    return remote ? "m:" + std::to_string(remote)
                  : "w:" + std::to_string(reinterpret_cast<uintptr_t>(window));
}
bool ownWindow(HWND window)
{
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    return process == GetCurrentProcessId();
}
std::vector<SwitchWindow> localWindows()
{
    std::vector<SwitchWindow> result;
    EnumWindows(
        [](HWND window, LPARAM context) -> BOOL {
            if (!IsWindowVisible(window) || ownWindow(window))
                return TRUE;
            auto style = GetWindowLongPtrW(window, GWL_EXSTYLE);
            if ((style & WS_EX_TOOLWINDOW) || (!(style & WS_EX_APPWINDOW) && GetWindow(window, GW_OWNER)))
                return TRUE;
            DWORD cloaked = 0;
            if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
                return TRUE;
            auto title = windowText(window);
            if (title.empty())
                return TRUE;
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            std::wstring app = L"Application";
            HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
            if (handle)
            {
                wchar_t path[32768];
                DWORD size = 32768;
                if (QueryFullProcessImageNameW(handle, 0, path, &size))
                    app = std::filesystem::path(path).stem().wstring();
                CloseHandle(handle);
            }
            reinterpret_cast<std::vector<SwitchWindow> *>(context)->push_back(
                {window, process, 0, std::move(app), std::move(title)});
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&result));
    return result;
}
void activateWindow(const SwitchWindow &entry)
{
    DWORD process = 0;
    GetWindowThreadProcessId(entry.window, &process);
    if (!IsWindow(entry.window) || process != entry.process)
        throw std::runtime_error("Window is no longer available");
    if (GetForegroundWindow() == entry.window)
        return;
    if (IsHungAppWindow(entry.window))
        throw std::runtime_error("The selected window is not responding");
    auto previous = GetForegroundWindow();
    DWORD_PTR ignored = 0;
    if (previous && previous != entry.window)
        SendMessageTimeoutW(previous, WM_CANCELMODE, 0, 0, SMTO_ABORTIFHUNG, 100, &ignored);
    if (IsIconic(entry.window))
    {
        ShowWindowAsync(entry.window, SW_RESTORE);
        SendMessageTimeoutW(entry.window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 100, &ignored);
    }
    DWORD current = GetCurrentThreadId(),
          foreground = GetWindowThreadProcessId(GetForegroundWindow(), nullptr),
          target = GetWindowThreadProcessId(entry.window, nullptr);
    bool first = foreground && foreground != current && AttachThreadInput(current, foreground, TRUE);
    bool second =
        target && target != current && target != foreground && AttachThreadInput(current, target, TRUE);
    BringWindowToTop(entry.window);
    SetForegroundWindow(entry.window);
    if (target == current || second || target == foreground && first)
        SetActiveWindow(entry.window);
    if (second)
        AttachThreadInput(current, target, FALSE);
    if (first)
        AttachThreadInput(current, foreground, FALSE);
    // Cross-queue activation is asynchronous. Wait for the target's queue to
    // process it instead of treating a successful request as completed focus.
    SendMessageTimeoutW(entry.window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 150, &ignored);
    auto focused = GetForegroundWindow();
    bool success = focused == entry.window || (focused && GetAncestor(focused, GA_ROOTOWNER) == entry.window);
    if (!success)
        throw std::runtime_error("Windows did not allow the window to take focus");
}
void closeWindow(const SwitchWindow &entry)
{
    if (!IsWindow(entry.window))
        return;
    DWORD process = 0;
    GetWindowThreadProcessId(entry.window, &process);
    if (process != entry.process)
        throw std::runtime_error("Window is no longer available");
    if (!PostMessageW(entry.window, WM_CLOSE, 0, 0))
        throw std::runtime_error("Windows did not allow the window to close");
}
} // namespace arcsec
