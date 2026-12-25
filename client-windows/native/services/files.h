#pragma once
#include "platform/json.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stop_token>

namespace arcsec
{
struct FileEntry
{
    std::wstring name, path;
    bool directory = false;
    uint64_t size = 0;
};
class Files
{
  public:
    using Progress = std::function<void(uint64_t, uint64_t)>;
    static Json command(const Json &request, std::stop_token cancel = {});
    static std::vector<FileEntry> tree(std::wstring_view path, std::stop_token cancel = {});
    static void createFolder(std::wstring_view path, std::stop_token cancel = {});
    static void upload(std::wstring_view path, const std::filesystem::path &source,
                       std::stop_token cancel = {}, Progress progress = {},
                       std::wstring_view operation = L"drop-upload");
    static void download(std::wstring_view path, const std::filesystem::path &destination,
                         std::stop_token cancel = {}, Progress progress = {},
                         std::wstring_view operation = L"export-download");
};
Json fileRequest(std::wstring_view operation, std::wstring_view path = L"");
} // namespace arcsec
