#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <windows.h>

namespace arcsec
{
std::wstring wide(std::string_view value);
std::string utf8(std::wstring_view value);
std::wstring executable();
std::wstring quoteArgument(std::wstring_view value);
std::wstring windowText(HWND window);
void check(HRESULT result, const char *message);
void log(std::wstring_view message);
} // namespace arcsec
