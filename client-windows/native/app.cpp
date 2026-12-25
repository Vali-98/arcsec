#include "platform/apartment.h"
#include "platform/instance.h"
#include "platform/text.h"
#include "services/drag_worker.h"
#include "ui/launcher.h"
#include <algorithm>
#include <commctrl.h>
#include <cstdio>
#include <roapi.h>
#include <shellapi.h>

int arcsecStreamMain(int argc, char **argv);
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    int count = 0;
    auto values = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::wstring> args;
    for (int i = 0; i < count; i++)
        args.emplace_back(values[i]);
    LocalFree(values);
    if (count > 1 && args[1] == L"--drag-worker")
        return arcsec::runDragWorker();
    bool engine = false;
    for (const auto &arg : args)
        if (arg == L"--connect" || arg == L"--files" || arg == L"--check" || arg == L"--probe" ||
            arg == L"--pair" || arg == L"--headless" || arg == L"--drop-probe")
            engine = true;
    if (engine)
    {
        std::vector<std::string> encoded;
        for (const auto &arg : args)
            encoded.push_back(arcsec::utf8(arg));
        std::vector<char *> raw;
        for (auto &arg : encoded)
            raw.push_back(arg.data());
        return arcsecStreamMain(static_cast<int>(raw.size()), raw.data());
    }
    try
    {
        arcsec::Apartment apartment(RO_INIT_SINGLETHREADED);
        if (count > 1 && args[1] == L"--check-files")
        {
            auto entries = arcsec::Files::list(L"");
            std::printf("File channel available; %zu entries\n", entries.size());
            return 0;
        }
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES};
        InitCommonControlsEx(&controls);
        bool snapshot = count >= 3 && args[1] == L"--snapshot";
        bool background = std::find(args.begin(), args.end(), L"--background") != args.end();
        std::unique_ptr<arcsec::SingleInstance> instance;
        if (!snapshot)
        {
            instance = std::make_unique<arcsec::SingleInstance>(!background);
            if (!instance->primary())
                return 0;
        }
        arcsec::Launcher launcher(snapshot);
        if (snapshot)
        {
            launcher.snapshot(args[2], count >= 5 && args[4] == L"settings",
                              count >= 5 && args[4] == L"advanced", count >= 5 && args[4] == L"development");
            return 0;
        }
        auto window = launcher.create(background);
        instance->listen([window] { PostMessageW(window, WM_APP + 43, 0, 0); });
        auto result = launcher.run();
        instance.reset();
        return result;
    }
    catch (const std::exception &error)
    {
        arcsec::log(arcsec::wide(error.what()));
        std::fprintf(stderr, "ERROR: %s\n", error.what());
        return 1;
    }
}
