#include "drag_worker.h"
#include "platform/apartment.h"
#include "platform/text.h"
#include "transfer_manifest.h"
#include "virtual_data.h"
#include <condition_variable>
#include <cstdio>
#include <iostream>
#include <shellapi.h>
#include <shlobj.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace arcsec
{
namespace
{
std::mutex outputGate;
void output(const Json &value)
{
    std::lock_guard lock(outputGate);
    auto line = value.encode();
    std::fwrite(line.data(), 1, line.size(), stdout);
    std::fwrite("\n", 1, 1, stdout);
    std::fflush(stdout);
}
class Source final : public IDropSource
{
    LONG references = 1;
    std::shared_ptr<DragCache> cache;

  public:
    explicit Source(std::shared_ptr<DragCache> cache) : cache(std::move(cache))
    {
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override
    {
        if (!result)
            return E_POINTER;
        *result = nullptr;
        if (id != IID_IUnknown && id != IID_IDropSource)
            return E_NOINTERFACE;
        *result = static_cast<IDropSource *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return InterlockedIncrement(&references);
    }
    ULONG STDMETHODCALLTYPE Release() override
    {
        auto result = InterlockedDecrement(&references);
        if (!result)
            delete this;
        return result;
    }
    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL escape, DWORD) override
    {
        if (escape || cache->stopped() || (GetAsyncKeyState(VK_ESCAPE) & 0x8000))
            return DRAGDROP_S_CANCEL;
        return GetAsyncKeyState(VK_LBUTTON) & 0x8000 ? S_OK : DRAGDROP_S_DROP;
    }
    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override
    {
        return DRAGDROP_S_USEDEFAULTCURSORS;
    }
};
class InputBridge
{
    std::jthread worker;

  public:
    explicit InputBridge(std::shared_ptr<DragCache> cache)
    {
        DWORD source = GetCurrentThreadId();
        worker = std::jthread([source, cache](std::stop_token stop) {
            HWND previous = nullptr;
            POINT previousPoint{};
            WPARAM previousKeys = 0;
            bool started = false;
            std::mutex gate;
            std::unique_lock lock(gate);
            std::condition_variable_any wake;
            while (!stop.stop_requested())
            {
                GUITHREADINFO info{sizeof(info)};
                POINT point{};
                DWORD process = 0;
                if (GetGUIThreadInfo(source, &info) && info.hwndCapture &&
                    GetWindowThreadProcessId(info.hwndCapture, &process) == source &&
                    process == GetCurrentProcessId() && GetCursorPos(&point) &&
                    ScreenToClient(info.hwndCapture, &point))
                {
                    auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
                    WPARAM keys = (down(VK_LBUTTON) ? MK_LBUTTON : 0) | (down(VK_RBUTTON) ? MK_RBUTTON : 0) |
                                  (down(VK_SHIFT) ? MK_SHIFT : 0) | (down(VK_CONTROL) ? MK_CONTROL : 0) |
                                  (down(VK_MBUTTON) ? MK_MBUTTON : 0);
                    if (!started || previous != info.hwndCapture || previousPoint.x != point.x ||
                        previousPoint.y != point.y || previousKeys != keys || cache->stopped() ||
                        down(VK_ESCAPE))
                    {
                        LPARAM position =
                            MAKELPARAM(static_cast<SHORT>(point.x), static_cast<SHORT>(point.y));
                        PostMessageW(info.hwndCapture, WM_MOUSEMOVE, keys, position);
                        if (started && (previousKeys & MK_LBUTTON) && !(keys & MK_LBUTTON))
                            PostMessageW(info.hwndCapture, WM_LBUTTONUP, keys, position);
                        previous = info.hwndCapture;
                        previousPoint = point;
                        previousKeys = keys;
                        started = true;
                    }
                }
                wake.wait_for(lock, stop, std::chrono::milliseconds(16), [] { return false; });
            }
        });
    }
};
Microsoft::WRL::ComPtr<IDragSourceHelper2> dragImage(IDataObject *data, const FileEntry &first)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<IDragSourceHelper2> helper;
    if (FAILED(CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper))))
        return {};
    SHFILEINFOW file{};
    SHGetFileInfoW(first.name.c_str(), first.directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL,
                   &file, sizeof(file), SHGFI_ICON | SHGFI_USEFILEATTRIBUTES | SHGFI_LARGEICON);
    if (!file.hIcon)
        return {};
    ComPtr<IWICImagingFactory> imaging;
    ComPtr<IWICBitmap> image;
    ComPtr<IWICFormatConverter> converter;
    HRESULT status =
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&imaging));
    if (SUCCEEDED(status))
        status = imaging->CreateBitmapFromHICON(file.hIcon, &image);
    DestroyIcon(file.hIcon);
    if (FAILED(status) || FAILED(imaging->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(image.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
                                     nullptr, 0, WICBitmapPaletteTypeCustom)))
        return {};
    UINT width = 0, height = 0;
    converter->GetSize(&width, &height);
    if (!width || !height || width > 256 || height > 256)
        return {};
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = width;
    bitmap.bmiHeader.biHeight = -static_cast<LONG>(height);
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    void *bytes = nullptr;
    HBITMAP handle = CreateDIBSection(nullptr, &bitmap, DIB_RGB_COLORS, &bytes, nullptr, 0);
    if (!handle)
        return {};
    status = converter->CopyPixels(nullptr, width * 4, width * height * 4, static_cast<BYTE *>(bytes));
    helper->SetFlags(DSH_ALLOWDROPDESCRIPTIONTEXT);
    SHDRAGIMAGE drag{{static_cast<LONG>(width), static_cast<LONG>(height)},
                     {static_cast<LONG>(width / 2), 8},
                     handle,
                     0xffffffff};
    if (FAILED(status) || FAILED(helper->InitializeFromBitmap(&drag, data)))
    {
        DeleteObject(handle);
        return {};
    }
    return helper;
}
} // namespace
int runDragWorker()
{
    auto initialized = OleInitialize(nullptr);
    try
    {
        check(initialized, "Cannot initialize file drag");
        std::string line;
        if (!std::getline(std::cin, line))
            throw std::runtime_error("Missing drag manifest");
        Apartment apartment(RO_INIT_SINGLETHREADED);
        std::vector<FileEntry> entries;
        for (const auto &item : Json::parse(line).at(L"entries").items())
        {
            auto size = item.at(L"size").number();
            if (size < 0 || size > 2ull * 1024 * 1024 * 1024)
                throw std::runtime_error("Invalid dragged file size");
            entries.push_back({item.at(L"name").text(), item.at(L"path").text(),
                               item.at(L"directory").boolean(), item.at(L"exported").boolean(),
                               static_cast<uint64_t>(size)});
        }
        auto cache = std::make_shared<DragCache>(
            entries,
            DragCache::Events{[](uint64_t copied, uint64_t total) {
                                  output(Json::object()
                                             .set(L"kind", Json::string(L"progress"))
                                             .set(L"copied", Json::number(static_cast<double>(copied)))
                                             .set(L"total", Json::number(static_cast<double>(total))));
                              },
                              [] { output(Json::object().set(L"kind", Json::string(L"ready"))); },
                              [](std::wstring message) {
                                  output(Json::object()
                                             .set(L"kind", Json::string(L"error"))
                                             .set(L"message", Json::string(message)));
                              }});
        Microsoft::WRL::ComPtr<VirtualData> data;
        data.Attach(new VirtualData(cache));
        auto image = dragImage(data.Get(), entries.front());
        output(Json::object().set(L"kind", Json::string(L"prepared")));
        if (!std::getline(std::cin, line) || line != "BEGIN")
            return 0;
        Microsoft::WRL::ComPtr<Source> source;
        source.Attach(new Source(cache));
        DWORD effect = 0;
        HRESULT status;
        {
            InputBridge bridge(cache);
            status = DoDragDrop(data.Get(), source.Get(), DROPEFFECT_COPY, &effect);
        }
        cache->finishedOle();
        bool copied = status == DRAGDROP_S_DROP && (effect & DROPEFFECT_COPY);
        output(Json::object().set(L"kind", Json::string(L"dropped")).set(L"copied", Json::boolean(copied)));
        if (copied)
        {
            while (!cache->stopped() && GetTickCount64() - cache->lastActivity() < 30000)
            {
                MsgWaitForMultipleObjectsEx(0, nullptr, 50, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                {
                    if (message.message == WM_QUIT)
                        cache->stop();
                    else
                    {
                        TranslateMessage(&message);
                        DispatchMessageW(&message);
                    }
                }
            }
            if (!cache->complete() && !cache->stopped())
                output(Json::object()
                           .set(L"kind", Json::string(L"error"))
                           .set(L"message", Json::string(L"File transfer stopped responding")));
        }
        cache->stop();
        source.Reset();
        data.Reset();
        cache.reset();
        OleUninitialize();
        return copied ? 0 : 2;
    }
    catch (const std::exception &failure)
    {
        try
        {
            output(Json::object()
                       .set(L"kind", Json::string(L"error"))
                       .set(L"message", Json::string(wide(failure.what()))));
        }
        catch (...)
        {
        }
        if (SUCCEEDED(initialized))
            OleUninitialize();
        return 1;
    }
}
} // namespace arcsec
