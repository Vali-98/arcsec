#include "platform/json.h"
#include "platform/process.h"
#include "platform/text.h"
#include "services/files.h"
#include "services/virtual_data.h"
#include "services/transfer_manifest.h"
#include "ui/stream_view.h"
#include "ui/panel_window.h"
#include "services/direct_transfers.h"
#include "input/drag_guard.h"
#include "input/drag_boundary.h"
#include "audio/default_device_notifications.h"
#include "ui/notifications.h"
#include <shlobj.h>
#include <cstring>
#include <array>
#include <fcntl.h>
#include <fstream>
#include <future>
#include <io.h>
#include <iostream>
#include <roapi.h>
#include <shellapi.h>

using namespace arcsec;
namespace
{
void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}
void writeFrame(std::string_view value)
{
    uint32_t count = static_cast<uint32_t>(value.size());
    unsigned char header[]{static_cast<unsigned char>(count >> 24), static_cast<unsigned char>(count >> 16),
                           static_cast<unsigned char>(count >> 8), static_cast<unsigned char>(count)};
    std::fwrite(header, 1, 4, stdout);
    std::fwrite(value.data(), 1, value.size(), stdout);
    std::fflush(stdout);
}
std::string readFrame()
{
    unsigned char header[4]{};
    require(std::fread(header, 1, 4, stdin) == 4, "Missing frame");
    uint32_t size = 0;
    for (auto byte : header)
        size = (size << 8) | byte;
    require(size > 0 && size <= 65536, "Invalid frame size");
    std::string result(size, '\0');
    require(std::fread(result.data(), 1, size, stdin) == size, "Truncated frame");
    return result;
}
int fixture(std::wstring_view mode, const std::vector<std::wstring> &args)
{
    if (mode == L"--hang")
    {
        Sleep(INFINITE);
        return 0;
    }
    if (mode == L"--args")
    {
        auto array = Json::array();
        for (size_t i = 2; i < args.size(); ++i)
            array.append(Json::string(args[i]));
        std::cout << array.encode() << '\n';
        return 0;
    }
    if (mode == L"--files")
    {
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
        std::fwrite("ARCF", 1, 4, stdout);
        std::fflush(stdout);
        auto request = Json::parse(readFrame());
        auto operation = request.at(L"operation").text();
        if (operation == L"list")
            writeFrame(
                R"({"ok":true,"entries":[{"name":"z.txt","path":"z.txt","directory":false,"size":3},{"name":"a","path":"a","directory":true,"size":0}]})");
        else if (operation == L"desktop-drag-begin")
        {
            require(request.at(L"x").number() < 2 && request.at(L"y").number() > 30000 &&
                        request.at(L"y").number() < 36000,
                    "Drag origin changed");
            writeFrame(R"({"ok":true,"nonce":4026531841})");
        }
        else if (operation == L"download")
        {
            writeFrame(R"({"ok":true,"size":7})");
            writeFrame("abc");
            writeFrame("defg");
        }
        else if (operation == L"bad-download")
        {
            writeFrame(R"({"ok":true,"size":2})");
            writeFrame("too many bytes");
        }
        else if (operation == L"upload")
        {
            writeFrame(R"({"ok":true})");
            auto data = readFrame();
            writeFrame(data == "upload fixture" ? R"({"ok":true})"
                                                : R"({"ok":false,"error":"Upload changed"})");
        }
        else if (operation == L"bad-frame")
        {
            unsigned char invalid[]{0xff, 0xff, 0xff, 0xff};
            std::fwrite(invalid, 1, 4, stdout);
            std::fflush(stdout);
        }
        else
            writeFrame(R"({"ok":false,"error":"Fixture failure"})");
        return 0;
    }
    return 2;
}
void jsonChecks()
{
    auto value = Json::object()
                     .set(L"text", Json::string(L"Quotes \" \\ \n \u65e5\u672c\u8a9e"))
                     .set(L"array", Json::array().append(Json::number(42)).append(Json::boolean(true)));
    auto decoded = Json::parse(value.encode());
    require(decoded.at(L"text").text() == value.at(L"text").text(), "Unicode JSON roundtrip failed");
    require(!decoded.has(L"missing"), "Absent JSON property reported present");
    auto items = decoded.at(L"array").items();
    require(items.size() == 2 && items[0].number() == 42 && items[1].boolean(), "JSON array failed");
    bool rejected = false;
    try
    {
        Json::parse("{broken");
    }
    catch (...)
    {
        rejected = true;
    }
    require(rejected, "Invalid JSON accepted");
}
void processChecks()
{
    const std::vector<std::wstring> arguments{L"", L"a b", L"quote\"tail\\", L"\u65e5\u672c\u8a9e",
                                              L"\\\\server\\folder\\"};
    std::vector<std::wstring> command{L"--args"};
    command.insert(command.end(), arguments.begin(), arguments.end());
    auto result = runProcess(command);
    require(result.code == 0, "Helper failed");
    auto values = Json::parse(result.output).items();
    require(values.size() == arguments.size(), "Argument count changed");
    for (size_t i = 0; i < values.size(); ++i)
        require(values[i].text() == arguments[i], "Quoted argument changed");
    Process child;
    child.startBinary({L"--hang"});
    auto blocked = std::async(std::launch::async, [&] {
        try
        {
            std::string bytes(8 * 1024 * 1024, 'x');
            child.write(bytes);
            return false;
        }
        catch (...)
        {
            return true;
        }
    });
    require(blocked.wait_for(std::chrono::milliseconds(100)) == std::future_status::timeout,
            "Writer did not block");
    child.stop();
    require(blocked.wait_for(std::chrono::seconds(2)) == std::future_status::ready && blocked.get(),
            "Cancel did not unblock pipe writer");
}
void filesChecks()
{
    auto entries = Files::list(L"");
    require(entries.size() == 2 && entries[0].directory && entries[1].size == 3, "Folder sorting failed");
    bool rejected = false;
    try
    {
        Files::command(fileRequest(L"bad-frame"));
    }
    catch (...)
    {
        rejected = true;
    }
    require(rejected, "Oversized file frame accepted");
    auto directory = std::filesystem::temp_directory_path() /
                     (L"ArcsecNativeTest-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(directory);
    try
    {
        auto output = directory / L"copy.txt";
        Files::download(L"fixture", output);
        std::ifstream input(output, std::ios::binary);
        std::string text((std::istreambuf_iterator<char>(input)), {});
        input.close();
        require(text == "abcdefg", "Download contents changed");
        rejected = false;
        try
        {
            Files::download(L"fixture", output, {}, {}, L"bad-download");
        }
        catch (...)
        {
            rejected = true;
        }
        require(rejected, "Oversized download chunk accepted");
        std::ifstream unchanged(output, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(unchanged), {});
        unchanged.close();
        require(text == "abcdefg", "Failed copy replaced destination");
        auto source = directory / L"upload.txt";
        {
            std::ofstream write(source, std::ios::binary);
            write << "upload fixture";
        }
        Files::upload(L"fixture", source);
        size_t count = 0;
        for (const auto &item : std::filesystem::directory_iterator(directory))
        {
            (void)item;
            ++count;
        }
        require(count == 2, "Incomplete download left a temporary file");
    }
    catch (...)
    {
        std::filesystem::remove_all(directory);
        throw;
    }
    std::filesystem::remove_all(directory);
}
void oleChecks()
{
    auto root =
        std::filesystem::temp_directory_path() / (L"ArcsecOleTest-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(root);
    try
    {
        auto cache = std::make_shared<DragCache>(
            std::vector<FileEntry>{{L"Folder", L"folder", true, false, 0},
                                   {L"Folder/\u65e5\u672c.txt", L"fixture", false, false, 7}},
            DragCache::Events{}, root);
        Microsoft::WRL::ComPtr<VirtualData> data;
        data.Attach(new VirtualData(cache));
        FORMATETC descriptor{static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW)),
                             nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM medium{};
        check(data->GetData(&descriptor, &medium), "Cannot read native file descriptors");
        auto group = static_cast<FILEGROUPDESCRIPTORW *>(GlobalLock(medium.hGlobal));
        require(group && group->cItems == 2, "Wrong native descriptor count");
        require(std::wstring(group->fgd[1].cFileName) == L"Folder\\\u65e5\u672c.txt" &&
                    group->fgd[1].nFileSizeLow == 7,
                "Native descriptor name or size changed");
        GlobalUnlock(medium.hGlobal);
        ReleaseStgMedium(&medium);
        FORMATETC content{static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILECONTENTS)), nullptr,
                          DVASPECT_CONTENT, 1, TYMED_ISTREAM};
        check(data->GetData(&content, &medium), "Cannot create deferred file stream");
        STATSTG stat{};
        check(medium.pstm->Stat(&stat, STATFLAG_NONAME), "Cannot inspect deferred file stream");
        require(stat.cbSize.QuadPart == 7, "Deferred stream size changed");
        LARGE_INTEGER offset{};
        offset.QuadPart = 3;
        ULARGE_INTEGER position{};
        check(medium.pstm->Seek(offset, STREAM_SEEK_SET, &position), "Cannot seek deferred file metadata");
        require(position.QuadPart == 3, "Deferred stream seek changed");
        IStream *clone = nullptr;
        check(medium.pstm->Clone(&clone), "Cannot clone deferred stream");
        clone->Release();
        ReleaseStgMedium(&medium);
        FORMATETC shell{static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"ArcsecNativeTestShell")), nullptr,
                        DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        medium = {};
        medium.tymed = TYMED_HGLOBAL;
        medium.hGlobal = GlobalAlloc(GHND, 8);
        auto memory = GlobalLock(medium.hGlobal);
        std::memcpy(memory, "fixture", 8);
        GlobalUnlock(medium.hGlobal);
        check(data->SetData(&shell, &medium, TRUE), "Cannot retain shell drag metadata");
        check(data->GetData(&shell, &medium), "Cannot retrieve shell drag metadata");
        memory = GlobalLock(medium.hGlobal);
        require(std::memcmp(memory, "fixture", 8) == 0, "Shell metadata changed");
        GlobalUnlock(medium.hGlobal);
        ReleaseStgMedium(&medium);
        require(transferName(L"NUL.txt") == L"_NUL.txt", "Reserved Windows name not escaped");
        bool rejected = false;
        try
        {
            transferName(L"Folder/../escape");
        }
        catch (...)
        {
            rejected = true;
        }
        require(rejected, "Parent traversal accepted in drag manifest");
        data.Reset();
        cache.reset();
    }
    catch (...)
    {
        std::filesystem::remove_all(root);
        throw;
    }
    std::filesystem::remove_all(root);
}
void windowChecks()
{
    HWND pending = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 320, 200, nullptr, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    HWND video = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 320, 200, pending, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
    require(pending && video, "Cannot create hidden window fixture");
    {
        StreamView stream({});
        auto window = stream.create(video, 0, 0, false, false);
        require(!IsWindowVisible(window) && GetParent(video) == window,
                "Hidden stream fixture activated or failed to attach");
        stream.toggleFullscreen();
        stream.toggleFullscreen();
        require(IsWindow(pending), "Stream reparenting destroyed input owner guard");
        HWND badge = nullptr;
        EnumThreadWindows(
            GetCurrentThreadId(),
            [](HWND candidate, LPARAM context) -> BOOL {
                wchar_t name[80]{};
                GetClassNameW(candidate, name, 80);
                if (std::wstring_view(name) == L"ArcsecNativeStreamButton")
                {
                    *reinterpret_cast<HWND *>(context) = candidate;
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&badge));
        HRGN shape = CreateRectRgn(0, 0, 0, 0);
        require(badge && GetWindowRgn(badge, shape) != ERROR, "Missing stream button shape");
        int inset = MulDiv(4, GetDpiForWindow(badge), 96);
        require(PtInRegion(shape, inset, inset), "Stream button is circular instead of a rounded square");
        DeleteObject(shape);
        stream.close();
    }
    DestroyWindow(pending);
    auto owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, -30000, -30000, 100, 100,
                                 nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    auto panel = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, -30000, -30000, 100, 100, owner,
                                 nullptr, GetModuleHandleW(nullptr), nullptr);
    RECT bounds{-30000, -30000, -29900, -29900};
    restorePanel(panel, WS_OVERLAPPEDWINDOW | WS_VISIBLE, WS_EX_TOOLWINDOW, bounds, true);
    DestroyWindow(owner);
    require(IsWindow(panel) && IsWindowVisible(panel) && !GetWindow(panel, GW_OWNER),
            "Disconnect did not restore an independent visible panel");
    DestroyWindow(panel);
}
void dragGuardChecks()
{
    RECT area{100, 100, 740, 460};
    require(!outsideDragBoundary(area, {400, 480}, 48), "Windowed Dock buffer handed off too early");
    require(outsideDragBoundary(area, {400, 509}, 48), "Bottom drag did not export after passing the buffer");
    require(outsideDragBoundary(area, {741, 400}, 48), "Bottom buffer interfered with side export");
    require(outsideDragBoundary(area, {400, 461}, 0), "Fullscreen drag unexpectedly gained a bottom buffer");
    DragGuard guard;
    guard.update(1, 1);
    require(guard.armed && !guard.blocked, "Confirmed drag blocked before reaching an edge");
    require(guard.crossBoundary() && guard.blocked && !guard.armed,
            "Boundary did not protect the original Mac file");
    guard.update(1, 2);
    guard.update(2, 2);
    guard.update(0, 1);
    require(guard.blocked, "An old drag released a newer handoff");
    guard.update(0, 2);
    require(!guard.blocked, "Completed drag kept input blocked");
    guard.update(3, 3);
    require(guard.blocked && !guard.armed, "Incoming native drag did not suspend ordinary input");
}
void audioDeviceChecks()
{
    unsigned changes = 0;
    auto callback = new DefaultDeviceNotifications([&] { ++changes; });
    callback->OnDefaultDeviceChanged(eCapture, eConsole, L"test");
    callback->OnDefaultDeviceChanged(eRender, eCommunications, L"test");
    require(changes == 0, "Unrelated audio role restarted playback");
    callback->OnDefaultDeviceChanged(eRender, eConsole, L"test");
    callback->OnDefaultDeviceChanged(eRender, eConsole, nullptr);
    require(changes == 2, "Playback change or loss did not request device recreation");
    callback->Release();
}
void notificationChecks()
{
    auto owner = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, -30000, -30000, 100, 100,
                                 nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    {
        Notifications toast(owner);
        toast.notice(L"Test");
        HWND window = nullptr;
        EnumThreadWindows(
            GetCurrentThreadId(),
            [](HWND candidate, LPARAM context) -> BOOL {
                wchar_t name[80]{};
                GetClassNameW(candidate, name, 80);
                if (std::wstring_view(name) == L"ArcsecNativeNotifications")
                {
                    *reinterpret_cast<HWND *>(context) = candidate;
                    return FALSE;
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&window));
        BYTE alpha = 255;
        DWORD flags = 0;
        COLORREF key = 0;
        require(window && GetLayeredWindowAttributes(window, &key, &alpha, &flags) && alpha < 50,
                "Toast did not start with a fade");
        Sleep(80);
        toast.update();
        GetLayeredWindowAttributes(window, &key, &alpha, &flags);
        require(alpha > 40 && alpha < 240, "Toast fade did not advance smoothly");
        toast.transfer(L"Copying", 7, 7);
        toast.finish(true);
        require(!toast.active(), "Completed transfer toast was not dismissed immediately");
    }
    DestroyWindow(owner);
}
void directDropChecks()
{
    struct Move
    {
        WPARAM position;
        LPARAM state;
    };
    std::vector<Move> moves;
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"ArcsecDirectTest";
    type.lpfnWndProc = [](HWND window, UINT message, WPARAM w, LPARAM l) -> LRESULT {
        if (message == WM_APP + 20)
        {
            auto moves = reinterpret_cast<std::vector<Move> *>(GetWindowLongPtrW(window, GWLP_USERDATA));
            moves->push_back({w, l});
            return 0;
        }
        return DefWindowProcW(window, message, w, l);
    };
    RegisterClassW(&type);
    HWND video = CreateWindowExW(WS_EX_TOOLWINDOW, type.lpszClassName, L"", WS_POPUP, -30000, -30000, 640,
                                 360, nullptr, nullptr, type.hInstance, nullptr);
    SetWindowLongPtrW(video, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&moves));
    SetPropW(video, L"ArcsecWidth", reinterpret_cast<HANDLE>(1920));
    SetPropW(video, L"ArcsecHeight", reinterpret_cast<HANDLE>(1080));
    auto path = std::filesystem::temp_directory_path() /
                (L"ArcsecDirectTest-" + std::to_wstring(GetCurrentProcessId()) + L".txt");
    {
        std::ofstream output(path);
        output << "fixture";
    }
    std::wstring failure;
    {
        DirectTransfers transfer(video,
                                 {{}, {}, [&](std::wstring error) { failure = std::move(error); }, {}});
        auto packet = [&](unsigned phase, int x, int y) {
            POINT point{x, y};
            ClientToScreen(video, &point);
            uint32_t header[]{phase, static_cast<uint32_t>(point.x), static_cast<uint32_t>(point.y),
                              phase == 0 ? 1u : 0u};
            std::vector<std::byte> bytes(16);
            std::memcpy(bytes.data(), header, 16);
            if (phase == 0)
            {
                auto name = path.wstring();
                auto offset = bytes.size();
                bytes.resize(offset + (name.size() + 1) * 2);
                std::memcpy(bytes.data() + offset, name.c_str(), (name.size() + 1) * 2);
            }
            return transfer.packet(bytes);
        };
        require(packet(0, 0, 180), "Direct drag rejected");
        auto started = GetTickCount64();
        while (moves.empty() && failure.empty() && GetTickCount64() - started < 3000)
        {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                DispatchMessageW(&message);
            Sleep(1);
        }
        require(failure.empty() && !moves.empty(), "Direct drag preparation did not reach the input channel");
        require(packet(1, 320, 180) && packet(3, 600, 200), "Direct drag continuation rejected");
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&message);
        require(moves.size() >= 3, "Direct drag motion or drop missing");
        auto final = moves.back();
        require((static_cast<uint64_t>(final.state) >> 16) == 4026531841u && (final.state & 65535) == 1,
                "Direct drag nonce or release phase changed");
        require((final.position & 65535) > 60000 && ((final.position >> 16) & 65535) > 35000,
                "Direct drag stuck at the entry edge");
    }
    DestroyWindow(video);
    std::filesystem::remove(path);
}
} // namespace
int main()
{
    auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
    try
    {
        check(initialized, "Cannot initialize test services");
        int count = 0;
        auto raw = CommandLineToArgvW(GetCommandLineW(), &count);
        std::vector<std::wstring> args;
        for (int i = 0; i < count; ++i)
            args.emplace_back(raw[i]);
        LocalFree(raw);
        if (args.size() > 1)
            return fixture(args[1], args);
        jsonChecks();
        processChecks();
        filesChecks();
        oleChecks();
        windowChecks();
        directDropChecks();
        dragGuardChecks();
        audioDeviceChecks();
        notificationChecks();
        std::cout << "Native JSON, process cancellation, file protocol, OLE metadata, and hidden window "
                     "checks passed\n";
        RoUninitialize();
        return 0;
    }
    catch (const std::exception &failure)
    {
        std::cerr << failure.what() << '\n';
        if (SUCCEEDED(initialized))
            RoUninitialize();
        return 1;
    }
}
