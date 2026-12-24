#include "instance.h"
#include <sddl.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace arcsec
{
namespace
{
std::wstring instanceName()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        throw std::runtime_error("Cannot identify the current Windows user");
    DWORD length = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &length);
    std::vector<BYTE> buffer(length);
    BOOL read = GetTokenInformation(token, TokenUser, buffer.data(), length, &length);
    CloseHandle(token);
    if (!read)
        throw std::runtime_error("Cannot identify the current Windows user");
    LPWSTR sid = nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid, &sid))
        throw std::runtime_error("Cannot identify the current Windows user");
    std::wstring name = L"Local\\Arcsec.Client.";
    name += sid;
    LocalFree(sid);
    return name;
}
} // namespace
SingleInstance::SingleInstance(bool activateExisting)
{
    auto name = instanceName();
    mutex = CreateMutexW(nullptr, TRUE, name.c_str());
    if (!mutex)
        throw std::runtime_error("Cannot initialize Arcsec instance");
    owned = GetLastError() != ERROR_ALREADY_EXISTS;
    name += L".Activate";
    if (owned)
    {
        activation = CreateEventW(nullptr, FALSE, FALSE, name.c_str());
        shutdown = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!activation || !shutdown)
        {
            if (activation)
                CloseHandle(activation);
            if (shutdown)
                CloseHandle(shutdown);
            ReleaseMutex(mutex);
            CloseHandle(mutex);
            throw std::runtime_error("Cannot initialize Arcsec activation");
        }
    }
    else if (activateExisting)
    {
        for (unsigned attempt = 0; attempt < 20; ++attempt)
        {
            HANDLE existing = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str());
            if (existing)
            {
                SetEvent(existing);
                CloseHandle(existing);
                break;
            }
            Sleep(25);
        }
    }
}
SingleInstance::~SingleInstance()
{
    if (shutdown)
        SetEvent(shutdown);
    if (worker.joinable())
        worker.join();
    if (activation)
        CloseHandle(activation);
    if (shutdown)
        CloseHandle(shutdown);
    if (owned)
        ReleaseMutex(mutex);
    if (mutex)
        CloseHandle(mutex);
}
void SingleInstance::listen(std::function<void()> activate)
{
    if (!owned || worker.joinable())
        return;
    worker = std::thread([this, activate = std::move(activate)] {
        HANDLE events[]{shutdown, activation};
        while (WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
            activate();
    });
}
} // namespace arcsec
