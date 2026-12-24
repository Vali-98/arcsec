#pragma once
#include "files.h"
#include <filesystem>
#include <stop_token>
#include <vector>

namespace arcsec
{
struct LocalFile
{
    std::filesystem::path source;
    std::wstring relative;
    bool directory;
    uint64_t size;
};
std::vector<LocalFile> localManifest(const std::vector<std::wstring> &paths, std::stop_token stop = {});
std::wstring transferName(std::wstring_view relative);
std::wstring uniqueId();
bool validCapability(std::wstring_view value);
std::vector<FileEntry> expandExports(const std::vector<FileEntry> &roots, std::stop_token stop = {});
} // namespace arcsec
