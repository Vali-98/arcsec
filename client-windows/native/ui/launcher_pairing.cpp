#include "launcher.h"
#include "platform/text.h"
#include <algorithm>

namespace arcsec
{
void Launcher::pair()
{
    if (pairingBusy || pairPin.size() != 64)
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
    if (pairThread.joinable())
        pairThread.join();
    pairingBusy = true;
    auto pin = pairPin, host = settings.stream.host;
    auto port = settings.stream.port;
    pairThread = std::jthread([this, pin, host, port, code](std::stop_token stop) {
        try
        {
            Process child;
            child.start({L"--pair", L"--address", host, L"--port", std::to_wstring(port), L"--fingerprint", pin});
            std::stop_callback cancel(stop, [&] { child.stop(); });
            child.write(utf8(code) + "\n");
            child.closeInput();
            if (child.wait())
                throw std::runtime_error("Pairing failed. Check the code on the Mac.");
            if (!stop.stop_requested())
                post({Event::paired});
        }
        catch (const std::exception &failure)
        {
            if (!stop.stop_requested())
                post({Event::pairFailed, failure.what()});
        }
    });
}
} // namespace arcsec
