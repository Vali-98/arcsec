#include "settings.h"
#include "platform/text.h"
#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace arcsec
{
namespace
{
auto file()
{
    return settingsDirectory() / L"settings.ini";
}
std::wstring read(const wchar_t *section, const wchar_t *key, const wchar_t *fallback = L"")
{
    wchar_t result[4096]{};
    GetPrivateProfileStringW(section, key, fallback, result, 4096, file().c_str());
    return result;
}
bool option(const wchar_t *key, bool fallback = false)
{
    return read(L"application", key, fallback ? L"1" : L"0") == L"1";
}
void write(const wchar_t *section, const wchar_t *key, const std::wstring &value)
{
    if (!WritePrivateProfileStringW(section, key, value.c_str(), file().c_str()))
        throw std::runtime_error("Cannot save settings");
}
void ensureUnicode()
{
    auto path = file();
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE)
    {
        WORD mark = 0xfeff;
        DWORD size = 0;
        WriteFile(handle, &mark, 2, &size, nullptr);
        CloseHandle(handle);
    }
}
constexpr auto startupKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
} // namespace
Settings Settings::load()
{
    Settings value;
    value.stream = loadProfile();
    value.name = read(L"connection", L"name", L"Mac");
    value.background = option(L"background");
    value.unifiedSwitcher = option(L"unifiedSwitcher");
    value.directDrops = option(L"directDrops");
    value.transferToasts = option(L"transferToasts", true);
    value.switcherList = option(L"switcherList");
    try
    {
        value.buttonX = std::clamp(std::stod(read(L"overlay", L"x", L"0.92")), 0., 1.);
        value.buttonY = std::clamp(std::stod(read(L"overlay", L"y", L"0.04")), 0., 1.);
    }
    catch (...)
    {
    }
    return value;
}
void Settings::save() const
{
    ensureUnicode();
    saveProfile(stream);
    write(L"connection", L"name", name);
    saveOptions();
}
void Settings::saveOptions() const
{
    ensureUnicode();
    for (const auto &[key, enabled] :
         std::vector<std::pair<const wchar_t *, bool>>{{L"background", background},
                                                       {L"unifiedSwitcher", unifiedSwitcher},
                                                       {L"directDrops", directDrops},
                                                       {L"transferToasts", transferToasts},
                                                       {L"switcherList", switcherList}})
        write(L"application", key, enabled ? L"1" : L"0");
    write(L"input", L"cursor", std::to_wstring(stream.cursorMode));
    write(L"overlay", L"x", std::to_wstring(buttonX));
    write(L"overlay", L"y", std::to_wstring(buttonY));
}
ConnectionOptions Settings::connection(unsigned role) const
{
    return {stream.host, stream.port, stream.fingerprint, stream.token, {}, role};
}
std::vector<unsigned> bitrates()
{
    std::vector<unsigned> result{3, 5, 7, 10};
    for (unsigned value = 15; value <= 50; value += 5)
        result.push_back(value);
    return result;
}
bool startupEnabled()
{
    DWORD size = 0;
    return RegGetValueW(HKEY_CURRENT_USER, startupKey, L"Arcsec", RRF_RT_REG_SZ, nullptr, nullptr, &size) ==
               ERROR_SUCCESS &&
           size > 2;
}
void setStartup(bool enabled)
{
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, startupKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS)
        throw std::runtime_error("Cannot change startup setting");
    LSTATUS result;
    auto command = quoteArgument(executable()) + L" --background";
    if (enabled)
        result = RegSetValueExW(key, L"Arcsec", 0, REG_SZ, reinterpret_cast<const BYTE *>(command.c_str()),
                                static_cast<DWORD>((command.size() + 1) * 2));
    else
    {
        result = RegDeleteValueW(key, L"Arcsec");
        if (result == ERROR_FILE_NOT_FOUND)
            result = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    if (result != ERROR_SUCCESS)
        throw std::runtime_error("Cannot change startup setting");
}
} // namespace arcsec
