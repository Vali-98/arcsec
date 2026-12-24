#include "launcher.h"
#include "platform/text.h"
#include <algorithm>
#include <iomanip>
#include <roapi.h>
#include <shobjidl.h>
#include <sstream>

namespace arcsec
{
namespace
{
constexpr int refreshAction = 200, uploadAction = 201, openFolderAction = 202, parentAction = 203,
              cancelCopy = 204, entryAction = 1000, downloadAction = 20000;
std::wstring chooseFile(HWND owner, bool save, std::wstring_view name = L"")
{
    ComPtr<IFileDialog> dialog;
    if (save)
        check(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)),
              "Cannot open file dialog");
    else
        check(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)),
              "Cannot open file dialog");
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST));
    dialog->SetTitle(save ? L"Copy to Windows" : L"Copy to Mac");
    if (save)
        dialog->SetFileName(std::wstring(name).c_str());
    auto result = dialog->Show(owner);
    if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return {};
    check(result, "Cannot select file");
    ComPtr<IShellItem> item;
    check(dialog->GetResult(&item), "Cannot select file");
    PWSTR path = nullptr;
    check(item->GetDisplayName(SIGDN_FILESYSPATH, &path), "Cannot read file path");
    std::wstring value(path);
    CoTaskMemFree(path);
    return value;
}
std::wstring sizeLabel(uint64_t size)
{
    std::wostringstream result;
    result << std::fixed << std::setprecision(size >= 1048576 ? 1 : 0)
           << size / (size >= 1048576 ? 1048576. : 1024.) << (size >= 1048576 ? L" MB" : L" KB");
    return result.str();
}
} // namespace
void Launcher::drawFiles(Canvas &c, Rect r)
{
    c.box(r, theme::surface, 12);
    c.text(L"Shared folder", {r.x + 18, r.y + 10, 142, 36}, 17, theme::text, true);
    c.text(folderPath.empty() ? L"~/arcsec" : L"~/arcsec/" + folderPath, {r.x + 164, r.y + 10, r.w - 310, 36},
           12, theme::muted);
    for (auto [action, icon, offset] :
         {std::tuple{uploadAction, L"upload", 112.f}, std::tuple{openFolderAction, L"folder", 76.f},
          std::tuple{refreshAction, L"refresh", 40.f}})
    {
        Rect button{r.x + r.w - offset, r.y + 14, 28, 28};
        hits.push_back({action, button, icon});
        if (hovered == action)
            c.box(button, theme::hover, 6);
        c.icon(icon, {button.x + 3, button.y + 3, 22, 22});
    }
    Rect list{r.x + 1, r.y + 56, r.w - 2, std::max(0.f, r.h - 100)};
    c.box(list, theme::list);
    fileArea = list;
    float y = list.y - fileScroll;
    if (!folderPath.empty())
    {
        Rect row{list.x + 1, y, list.w - 2, 44};
        if (row.y >= list.y && row.y + row.h <= list.y + list.h)
        {
            hits.push_back({parentAction, row, L"Parent folder"});
            c.icon(L"up", {row.x + 14, y + 11, 22, 22});
            c.text(L"..", {row.x + 48, y, row.w - 60, 44});
        }
        y += 44;
    }
    for (size_t index = 0; index < fileEntries.size(); ++index)
    {
        const auto &item = fileEntries[index];
        Rect row{list.x + 1, y, list.w - 2, 44};
        int action = entryAction + static_cast<int>(index);
        if (row.y >= list.y && row.y + row.h <= list.y + list.h)
        {
            hits.push_back({action, row, item.name});
            if (hovered == action)
                c.box(row, 0x20262e);
            c.icon(item.directory ? L"folder" : L"file", {row.x + 14, y + 11, 22, 22});
            c.text(item.name, {row.x + 48, y, row.w - 180, 44});
            if (!item.directory)
            {
                c.text(sizeLabel(item.size), {row.x + row.w - 120, y, 76, 44}, 12, theme::muted, false,
                       DWRITE_TEXT_ALIGNMENT_TRAILING);
                Rect download{row.x + row.w - 36, y + 8, 28, 28};
                hits.push_back({downloadAction + static_cast<int>(index), download, L"Copy to Windows"});
                c.icon(L"download", {download.x + 3, download.y + 3, 22, 22});
            }
        }
        y += 44;
    }
    if (fileBusy && totalBytes)
    {
        float progress = std::min(1.f, static_cast<float>(copiedBytes) / totalBytes);
        c.box({r.x + 18, r.y + r.h - 34, r.w - 112, 4}, theme::button, 2);
        c.box({r.x + 18, r.y + r.h - 34, (r.w - 112) * progress, 4}, theme::accent, 2);
        hits.push_back({cancelCopy, {r.x + r.w - 44, r.y + r.h - 38, 28, 28}, L"Cancel copy"});
        c.icon(L"close", {r.x + r.w - 39, r.y + r.h - 33, 18, 18});
    }
    else
        c.text(fileBusy
                   ? L"Loading…"
                   : std::to_wstring(fileEntries.size()) + (fileEntries.size() == 1 ? L" item" : L" items"),
               {r.x + 18, r.y + r.h - 38, r.w - 36, 32}, 12, theme::muted);
}
void Launcher::startFileTask(std::function<void(std::stop_token)> task)
{
    if (fileBusy)
        return;
    if (fileThread.joinable())
        fileThread.join();
    fileBusy = true;
    copiedBytes = totalBytes = 0;
    fileThread = std::jthread([this, task = std::move(task)](std::stop_token stop) {
        auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
        try
        {
            check(initialized, "Cannot initialize Windows file services");
            task(stop);
        }
        catch (const std::exception &failure)
        {
            if (!stop.stop_requested())
                post({Event::fileFailed, failure.what()});
            else
                post({Event::fileDone, {}, 1});
        }
        if (SUCCEEDED(initialized))
            RoUninitialize();
    });
}
void Launcher::refreshFiles()
{
    if (!connected || fileBusy)
        return;
    auto path = folderPath;
    startFileTask([this, path](std::stop_token stop) {
        Event event{Event::filesLoaded};
        event.entries = Files::list(path, stop);
        if (!stop.stop_requested())
            post(std::move(event));
    });
}
void Launcher::handleFileEvent(Event value)
{
    if (value.kind == Event::fileProgress)
    {
        copiedBytes = value.copied;
        totalBytes = value.total;
        if (notifications && settings.transferToasts)
            notifications->transfer(L"Copying", copiedBytes, totalBytes);
    }
    else
    {
        fileBusy = false;
        copiedBytes = totalBytes = 0;
        if (value.kind == Event::filesLoaded)
            fileEntries = std::move(value.entries);
        else if (value.kind == Event::fileFailed)
            error(L"File operation failed", wide(value.text));
        else if (value.kind == Event::paired)
        {
            settings = Settings::load();
            pairing = false;
            pairPin.clear();
            errorMessage.clear();
            probe();
        }
        else if (value.kind == Event::fileDone)
        {
            if (notifications && settings.transferToasts)
                notifications->finish(value.code == 0);
            refreshFiles();
        }
    }
    layout();
}
void Launcher::fileAction(int action)
{
    if (!connected)
        return;
    if (action == cancelCopy)
    {
        fileThread.request_stop();
        return;
    }
    if (fileBusy)
        return;
    if (action == refreshAction)
    {
        refreshFiles();
        return;
    }
    if (action == parentAction)
    {
        auto slash = folderPath.find_last_of(L'/');
        folderPath = slash == std::wstring::npos ? L"" : folderPath.substr(0, slash);
        fileScroll = 0;
        refreshFiles();
        return;
    }
    if (action == openFolderAction)
    {
        auto path = folderPath;
        startFileTask([this, path](std::stop_token stop) {
            Files::openFolder(path, stop);
            post({Event::fileDone});
        });
        return;
    }
    auto progress = [this, last = ULONGLONG{}](uint64_t copied, uint64_t total) mutable {
        auto now = GetTickCount64();
        if (copied && copied != total && now - last < 80)
            return;
        last = now;
        Event event{Event::fileProgress};
        event.copied = copied;
        event.total = total;
        post(std::move(event));
    };
    if (action == uploadAction)
    {
        auto source = chooseFile(window, false);
        if (source.empty())
            return;
        auto path = (folderPath.empty() ? L"" : folderPath + L"/") +
                    std::filesystem::path(source).filename().wstring();
        startFileTask([this, path, source, progress](std::stop_token stop) {
            Files::upload(path, source, stop, progress);
            post({Event::fileDone});
        });
        return;
    }
    bool download = action >= downloadAction;
    size_t index = static_cast<size_t>(action - (download ? downloadAction : entryAction));
    if (index >= fileEntries.size())
        return;
    auto entry = fileEntries[index];
    if (!download && entry.directory)
    {
        folderPath = entry.path;
        fileScroll = 0;
        refreshFiles();
        return;
    }
    if (download)
    {
        auto destination = chooseFile(window, true, entry.name);
        if (destination.empty())
            return;
        startFileTask([this, entry, destination, progress](std::stop_token stop) {
            Files::download(entry.path, destination, stop, progress);
            post({Event::fileDone});
        });
    }
}
void Launcher::pair()
{
    if (fileBusy || pairPin.size() != 64)
        return;
    HWND field = nullptr;
    for (auto [id, handle] : fields)
        if (id == 106)
            field = handle;
    auto code = windowText(field);
    if (code.size() != 8 ||
        !std::all_of(code.begin(), code.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
    {
        error(L"Pairing failed", L"Enter the 8-digit code shown on the Mac.");
        return;
    }
    auto pin = pairPin, host = settings.stream.host;
    auto port = settings.stream.port;
    startFileTask([this, pin, host, port, code](std::stop_token stop) {
        Process child;
        child.start({L"--pair", L"--address", host, L"--port", std::to_wstring(port), L"--fingerprint", pin});
        std::stop_callback cancel(stop, [&] { child.stop(); });
        child.write(utf8(code) + "\n");
        child.closeInput();
        if (child.wait())
            throw std::runtime_error("Pairing failed. Check the code on the Mac.");
        post({Event::paired});
    });
}
void Launcher::dragSharedFile(size_t index)
{
    if (index >= fileEntries.size() || fileBusy)
        return;
    std::erase_if(exports, [](const auto &item) { return item->done(); });
    if (exports.size() >= 8 ||
        std::any_of(exports.begin(), exports.end(), [](const auto &item) { return item->dragging(); }))
        return;
    exports.push_back(
        std::make_unique<MacExport>(video, std::vector<FileEntry>{fileEntries[index]}, exportEvents()));
}
void Launcher::uploadSharedFiles(std::vector<std::wstring> paths)
{
    if (!connected || fileBusy)
        return;
    auto folder = folderPath;
    startFileTask([this, folder, paths = std::move(paths)](std::stop_token stop) {
        auto manifest = localManifest(paths, stop);
        uint64_t total = 0, copied = 0;
        for (const auto &item : manifest)
            total += item.size;
        ULONGLONG last = 0;
        for (const auto &item : manifest)
        {
            auto path = (folder.empty() ? L"" : folder + L"/") + item.relative;
            if (item.directory)
            {
                Files::createFolder(path, stop);
                continue;
            }
            Files::upload(path, item.source, stop, [&](uint64_t done, uint64_t) {
                auto now = GetTickCount64();
                if (done && copied + done != total && now - last < 80)
                    return;
                last = now;
                Event event{Event::fileProgress};
                event.copied = copied + done;
                event.total = total;
                post(std::move(event));
            });
            copied += item.size;
        }
        post({Event::fileDone});
    });
}
} // namespace arcsec
