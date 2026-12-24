#include "desktop.h"
#include "files.h"
#include "platform/text.h"
#include <roapi.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <urlmon.h>
#include <wincrypt.h>
#include <wrl/client.h>

namespace arcsec
{
Desktop::Desktop(std::function<void(std::wstring)> failure) : error(std::move(failure))
{
    worker = std::jthread([this](std::stop_token stop) {
        auto initialized = RoInitialize(RO_INIT_MULTITHREADED);
        if (FAILED(initialized))
        {
            if (error)
                error(L"Cannot initialize desktop integrations");
            return;
        }
        while (!stop.stop_requested())
        {
            Request request;
            {
                std::unique_lock lock(gate);
                ready.wait(lock, stop, [&] { return !queue.empty(); });
                if (stop.stop_requested())
                    break;
                request = std::move(queue.front());
                queue.pop_front();
            }
            try
            {
                Files::command(Json::parse(request.json), stop);
            }
            catch (const std::exception &failure)
            {
                if (request.reportError && !stop.stop_requested() && error)
                    error(wide(failure.what()));
            }
        }
        RoUninitialize();
    });
}
Desktop::~Desktop()
{
    worker.request_stop();
    ready.notify_all();
    if (worker.joinable())
        worker.join();
}
void Desktop::command(const Json &request, bool reportError)
{
    auto encoded = request.encode();
    {
        std::lock_guard lock(gate);
        if (queue.size() >= 128)
            throw std::runtime_error("Desktop request queue is full");
        queue.push_back({std::move(encoded), reportError});
    }
    ready.notify_one();
}
void Desktop::preferences(bool unified, bool drops)
{
    command(fileRequest(L"desktop-preferences")
                .set(L"linkReceiver", Json::boolean(true))
                .set(L"drops", Json::boolean(drops))
                .set(L"switcher", Json::boolean(unified)));
}
Json Desktop::decodeEvent(std::string_view encoded)
{
    if (encoded.empty() || encoded.size() > 1024 * 1024)
        throw std::runtime_error("Invalid desktop event size");
    DWORD size = 0;
    check(CryptStringToBinaryA(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64,
                               nullptr, &size, nullptr, nullptr)
              ? S_OK
              : E_INVALIDARG,
          "Invalid desktop event");
    std::string bytes(size, '\0');
    check(CryptStringToBinaryA(encoded.data(), static_cast<DWORD>(encoded.size()), CRYPT_STRING_BASE64,
                               reinterpret_cast<BYTE *>(bytes.data()), &size, nullptr, nullptr)
              ? S_OK
              : E_INVALIDARG,
          "Invalid desktop event");
    return Json::parse(bytes);
}
bool Desktop::openLink(std::wstring_view text)
{
    if (text.empty() || text.size() > 8192 || text.find(L'\0') != std::wstring_view::npos)
        return false;
    Microsoft::WRL::ComPtr<IUri> uri;
    if (FAILED(CreateUri(std::wstring(text).c_str(), Uri_CREATE_CANONICALIZE | Uri_CREATE_NO_IE_SETTINGS, 0,
                         &uri)))
        return false;
    DWORD scheme = 0;
    if (FAILED(uri->GetScheme(&scheme)) || (scheme != URL_SCHEME_HTTP && scheme != URL_SCHEME_HTTPS))
        return false;
    BSTR host = nullptr, user = nullptr, url = nullptr;
    uri->GetHost(&host);
    uri->GetUserInfo(&user);
    uri->GetAbsoluteUri(&url);
    bool valid = host && SysStringLen(host) > 0 && (!user || SysStringLen(user) == 0) && url;
    bool opened = valid && reinterpret_cast<INT_PTR>(
                               ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    SysFreeString(host);
    SysFreeString(user);
    SysFreeString(url);
    return opened;
}
} // namespace arcsec
