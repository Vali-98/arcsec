#pragma once
#include "canvas.h"
#include "latency_badge.h"
#include "model/settings.h"
#include "notifications.h"
#include "platform/process.h"
#include "platform/tray.h"
#include "services/desktop.h"
#include "services/direct_transfers.h"
#include "services/drop_target.h"
#include "services/files.h"
#include "services/mac_export.h"
#include "services/switcher.h"
#include "stream_view.h"
#include "performance_view.h"
#include <atomic>
#include <memory>
#include <thread>
#include <vector>

namespace arcsec
{
class Launcher
{
  public:
    explicit Launcher(bool fixture = false);
    ~Launcher();
    HWND create(bool background = false);
    void snapshot(const std::wstring &path, bool settingsPage = false, bool advanced = false, bool development = false);
    int run();

  private:
    struct Hit
    {
        int id;
        Rect rect;
        std::wstring name;
    };
    struct Event
    {
        enum Kind
        {
            line,
            exit,
            probe,
            integrationFailed,
            integrationProgress,
            transferDone,
            exportEnded,
            filesLoaded,
            fileDone,
            fileFailed,
            fileProgress,
            paired
        } kind;
        std::string text;
        DWORD code = 0;
        std::vector<FileEntry> entries;
        uint64_t copied = 0, total = 0;
    };
    static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM);
    LRESULT message(UINT, WPARAM, LPARAM);
    void draw(Canvas &canvas, float width, float height);
    void paint();
    void layout();
    void click(int id);
    void saveForm();
    void button(Canvas &, int id, std::wstring_view label, Rect rect, bool destructive = false);
    void checkbox(Canvas &, int id, std::wstring_view label, bool checked, float x, float y);
    void createFields();
    void updateFieldFont();
    void showFields(bool visible);
    void connect();
    void disconnect();
    void handleEvent(Event value);
    void probe();
    void post(Event value);
    void error(std::wstring title, std::wstring message);
    void toggleFullscreen();
    void suspendInput(bool suspended);
    void focusVideo();
    void setMenu(bool open);
    void finishStream();
    void drawFiles(Canvas &, Rect);
    void fileAction(int);
    void refreshFiles();
    void startFileTask(std::function<void(std::stop_token)>);
    void handleFileEvent(Event);
    void pair();
    void initializeIntegrations();
    void desktopEvent(std::string_view encoded);
    void updateDirectDrops();
    void acceptMacExport(const Json &event);
    MacExport::Events exportEvents();
    void dragSharedFile(size_t index);
    void uploadSharedFiles(std::vector<std::wstring> paths);
    Settings settings;
    Canvas canvas;
    PerformanceView performanceView;
    Tray tray;
    ComPtr<ID2D1HwndRenderTarget> target;
    HWND window = nullptr, pending = nullptr, video = nullptr;
    std::vector<std::pair<int, HWND>> fields;
    std::vector<Hit> hits;
    std::unique_ptr<Process> stream;
    std::unique_ptr<StreamView> streamView;
    std::unique_ptr<Notifications> notifications;
    std::unique_ptr<LatencyBadge> latency;
    std::unique_ptr<Desktop> desktop;
    std::unique_ptr<UnifiedSwitcher> switcher;
    std::unique_ptr<DirectTransfers> directTransfers;
    std::vector<std::unique_ptr<MacExport>> exports;
    std::unique_ptr<FolderDropTarget> folderDrop;
    Rect fileArea;
    int pressedFile = -1;
    POINT filePress{};
    bool draggedFile = false;
    bool unifiedRouting = false;
    std::thread connectionThread, probeThread;
    std::jthread fileThread;
    std::vector<FileEntry> fileEntries;
    std::wstring folderPath;
    bool fileBusy = false, pairing = false;
    bool probeAgain = false;
    uint64_t copiedBytes = 0, totalBytes = 0;
    float fileScroll = 0;
    std::atomic<bool> closing = false, probing = false;
    bool fixture = false, pageSettings = false, pageDevelopment = false, advanced = false, available = false, connecting = false,
         connected = false, menu = false, fullscreen = false, exitRequested = false;
    int hovered = 0;
    float width = 1050, height = 740, scroll = 0;
    UINT dpi = 96;
    HFONT font = nullptr;
    std::wstring errorTitle, errorMessage, pairPin;
    RECT saved{};
    DWORD savedStyle = 0;
    LONG_PTR launcherStyle = 0, launcherExStyle = 0;
    RECT launcherBounds{};
    bool hideAfterDisconnect = false;
    bool disconnectRequested = false;
    double handleX = .92, handleY = .04;
    bool handleDragging = false;
    POINT handlePress{};
    double startX = 0, startY = 0;
};
} // namespace arcsec
