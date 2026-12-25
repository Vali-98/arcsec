#include "launcher.h"
#include "dark_choice.h"
#include "launcher_actions.h"
#include "platform/text.h"
#include "services/drag_cache.h"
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
Launcher::Launcher(bool sample) : fixture(sample)
{
    if (!fixture)
        settings = Settings::load();
    handleX = settings.buttonX;
    handleY = settings.buttonY;
}
Launcher::~Launcher()
{
    closing = true;
    fileThread.request_stop();
    if (fileThread.joinable())
        fileThread.join();
    disconnect();
    if (connectionThread.joinable())
        connectionThread.join();
    if (probeThread.joinable())
        probeThread.join();
    for (auto [id, field] : fields)
        if (IsWindow(field))
            DestroyWindow(field);
    if (font)
        DeleteObject(font);
}
HWND Launcher::create(bool background)
{
    pruneDragCaches();
    if(!fixture&&startupEnabled())setStartup(true);
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ArcsecNativeLauncher";
    type.lpfnWndProc = procedure;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.hIcon = LoadIconW(type.hInstance, MAKEINTRESOURCEW(101));
    type.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    RegisterClassW(&type);
    window = CreateWindowExW(0, type.lpszClassName, L"Arcsec", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, 1050, 780, nullptr, nullptr, type.hInstance, this);
    if (!window)
        throw std::runtime_error("Cannot create Arcsec window");
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    dpi = GetDpiForWindow(window);
    RECT initial{0, 0, MulDiv(1050, dpi, 96), MulDiv(740, dpi, 96)};
    AdjustWindowRectExForDpi(&initial, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    SetWindowPos(window, nullptr, 0, 0, initial.right - initial.left, initial.bottom - initial.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    createFields();
    tray.attach(window);
    folderDrop = std::make_unique<FolderDropTarget>(
        window,
        [this](POINT point) {
            ScreenToClient(window, &point);
            return connected && !pageSettings && !pageDevelopment && !fileBusy &&
                   fileArea.contains(point.x * 96.f / dpi, point.y * 96.f / dpi);
        },
        [this](std::vector<std::wstring> paths) { uploadSharedFiles(std::move(paths)); });
    SetTimer(window, 1, 1000, nullptr);
    if (!background)
        ShowWindow(window, SW_SHOW);
    probe();
    return window;
}
int Launcher::run()
{
    MSG value{};
    while (GetMessageW(&value, nullptr, 0, 0) > 0)
    {
        if (!IsDialogMessageW(window, &value))
        {
            TranslateMessage(&value);
            DispatchMessageW(&value);
        }
    }
    return static_cast<int>(value.wParam);
}
void Launcher::snapshot(const std::wstring &path, bool settingsPage, bool expanded, bool development)
{
    pageSettings = settingsPage;
#ifdef ARCSEC_DEVELOPMENT_UI
    pageDevelopment = development;
    if(development)performanceView.fixture();
#else
    (void)development;
#endif
    advanced = expanded;
    available = true;
    canvas.snapshot(path, 1050, 740, [&](Canvas &drawing) { draw(drawing, 1050, 740); });
}
LRESULT CALLBACK Launcher::procedure(HWND handle, UINT message, WPARAM w, LPARAM l)
{
    auto self = reinterpret_cast<Launcher *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
        self = static_cast<Launcher *>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams);
        self->window = handle;
        SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self)
        try
        {
            return self->message(message, w, l);
        }
        catch (const std::exception &error)
        {
            self->error(L"Arcsec", wide(error.what()));
            return 0;
        }
    return DefWindowProcW(handle, message, w, l);
}
void Launcher::paint()
{
    PAINTSTRUCT paint{};
    BeginPaint(window, &paint);
    if (!target)
    {
        RECT area{};
        GetClientRect(window, &area);
        check(canvas.factory()->CreateHwndRenderTarget(
                  D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                               D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_IGNORE),
                                               static_cast<float>(dpi), static_cast<float>(dpi)),
                  D2D1::HwndRenderTargetProperties(window, D2D1::SizeU(area.right, area.bottom)), &target),
              "Cannot create window renderer");
        canvas.bind(target.Get());
    }
    target->BeginDraw();
    draw(canvas, width, height);
    auto result = target->EndDraw();
    if (result == D2DERR_RECREATE_TARGET)
    {
        canvas.bind(nullptr);
        target.Reset();
    }
    EndPaint(window, &paint);
}
} // namespace arcsec
