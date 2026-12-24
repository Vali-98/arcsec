#include "text.h"
#include "ui/profile.h"
#include <fstream>
#include <mutex>
#include <stdexcept>

namespace arcsec
{
std::wstring wide(std::string_view value)
{
    if (value.empty())
        return {};
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                   static_cast<int>(value.size()), nullptr, 0);
    if (!size)
        throw std::runtime_error("Invalid UTF-8 text");
    std::wstring result(size, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), size);
    return result;
}
std::string utf8(std::wstring_view value)
{
    if (value.empty())
        return {};
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                                   static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (!size)
        throw std::runtime_error("Invalid Unicode text");
    std::string result(size, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), size, nullptr, nullptr);
    return result;
}
std::wstring executable()
{
    std::wstring result(32768, L'\0');
    auto size = GetModuleFileNameW(nullptr, result.data(), static_cast<DWORD>(result.size()));
    if (!size || size == result.size())
        throw std::runtime_error("Cannot locate Arcsec");
    result.resize(size);
    return result;
}
std::wstring quoteArgument(std::wstring_view value)
{
    std::wstring result = L"\"";
    size_t slashes = 0;
    for (wchar_t c : value)
    {
        if (c == L'\\')
        {
            ++slashes;
            continue;
        }
        if (c == L'\"')
        {
            result.append(slashes * 2 + 1, L'\\');
            result += c;
        }
        else
        {
            result.append(slashes, L'\\');
            result += c;
        }
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    return result + L"\"";
}
std::wstring windowText(HWND window)
{
    int size = GetWindowTextLengthW(window);
    std::wstring result(static_cast<size_t>(size) + 1, L'\0');
    GetWindowTextW(window, result.data(), size + 1);
    result.resize(size);
    return result;
}
void check(HRESULT result, const char *message)
{
    if (FAILED(result))
        throw std::runtime_error(message);
}
void log(std::wstring_view message)
{
    // Desktop-event payloads, URLs, capabilities, and credentials never enter logs.
    static std::mutex gate;
    std::lock_guard lock(gate);
    try
    {
        SYSTEMTIME time{};
        GetLocalTime(&time);
        wchar_t name[80];
        swprintf_s(name, L"native-%04u-%02u-%02u.log", time.wYear, time.wMonth, time.wDay);
        std::ofstream out(settingsDirectory() / L"logs" / name, std::ios::app | std::ios::binary);
        out << utf8(message) << '\n';
    }
    catch (...)
    {
    }
}
} // namespace arcsec
