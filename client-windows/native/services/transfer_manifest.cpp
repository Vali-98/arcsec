#include "transfer_manifest.h"
#include "platform/text.h"
#include <algorithm>
#include <cwctype>
#include <set>

namespace arcsec
{
namespace
{
struct CaseLess
{
    bool operator()(const std::wstring &a, const std::wstring &b) const
    {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};
bool reserved(std::wstring name)
{
    std::transform(name.begin(), name.end(), name.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
    name = name.substr(0, name.find(L'.'));
    return name == L"CON" || name == L"PRN" || name == L"AUX" || name == L"NUL" ||
           (name.size() == 4 && (name.starts_with(L"COM") || name.starts_with(L"LPT")) && name[3] >= L'1' &&
            name[3] <= L'9');
}
} // namespace
std::wstring uniqueId()
{
    GUID id{};
    check(CoCreateGuid(&id), "Cannot prepare drag");
    wchar_t value[40];
    StringFromGUID2(id, value, 40);
    return std::wstring(value + 1, 36);
}
bool validCapability(std::wstring_view value)
{
    if (value.size() != 36)
        return false;
    for (size_t i = 0; i < value.size(); ++i)
    {
        bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? value[i] != L'-' : !iswxdigit(value[i]))
            return false;
    }
    return true;
}
std::vector<LocalFile> localManifest(const std::vector<std::wstring> &paths, std::stop_token stop)
{
    std::vector<LocalFile> result;
    std::set<std::wstring, CaseLess> names;
    std::function<void(const std::filesystem::path &, std::wstring, unsigned)> add =
        [&](const auto &path, std::wstring relative, unsigned depth) {
            if (stop.stop_requested())
                throw std::runtime_error("Copy canceled");
            if (depth > 64 || result.size() >= 10000)
                throw std::runtime_error("Transfer has too many items or nested folders");
            auto attributes = GetFileAttributesW(path.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES)
                throw std::runtime_error("Cannot read dragged item");
            if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
                throw std::runtime_error("Symbolic links cannot be copied");
            if (!names.insert(relative).second)
                throw std::runtime_error("Items with the same destination name cannot be copied together");
            bool directory = (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            uint64_t size = directory ? 0 : std::filesystem::file_size(path);
            if (size > 2ull * 1024 * 1024 * 1024)
                throw std::runtime_error("Only files up to 2 GB can be copied");
            result.push_back({path, relative, directory, size});
            if (directory)
                for (const auto &child : std::filesystem::directory_iterator(path))
                    add(child.path(), relative + L"/" + child.path().filename().wstring(), depth + 1);
        };
    if (paths.empty() || paths.size() > 256)
        throw std::runtime_error("Choose fewer items to drag");
    for (const auto &path : paths)
    {
        auto source = std::filesystem::path(path).lexically_normal();
        if (!source.is_absolute())
            throw std::runtime_error("Invalid dragged path");
        auto name = source.filename().wstring();
        if (name.empty())
            throw std::runtime_error("Drive roots cannot be copied");
        add(source, name, 0);
    }
    return result;
}
std::wstring transferName(std::wstring_view relative)
{
    std::wstring result;
    size_t offset = 0;
    while (offset <= relative.size())
    {
        auto end = relative.find(L'/', offset);
        if (end == std::wstring_view::npos)
            end = relative.size();
        auto part = std::wstring(relative.substr(offset, end - offset));
        if (part.empty() || part == L"." || part == L"..")
            throw std::runtime_error("Invalid folder manifest name");
        for (auto &c : part)
            if (c < 32 || std::wstring_view(L"<>:\"\\|?*").find(c) != std::wstring_view::npos)
                c = L'_';
        while (!part.empty() && (part.back() == L'.' || part.back() == L' '))
            part.pop_back();
        if (part.empty())
            part = L"File";
        if (reserved(part))
            part = L"_" + part;
        if (part.size() > 255)
            throw std::runtime_error("A file name is too long for Windows");
        if (!result.empty())
            result += L'\\';
        result += part;
        if (result.size() > 259)
            throw std::runtime_error("Folder paths are too long for native drag and drop");
        if (end == relative.size())
            break;
        offset = end + 1;
    }
    return result;
}
std::vector<FileEntry> expandExports(const std::vector<FileEntry> &roots, std::stop_token stop)
{
    std::vector<FileEntry> result;
    std::set<std::wstring, CaseLess> names;
    for (const auto &root : roots)
    {
        if ((root.exported && !validCapability(root.path)) || root.name.find(L'/') != std::wstring::npos)
            throw std::runtime_error("Invalid dragged item");
        auto add = [&](FileEntry entry) {
            auto safe = transferName(entry.name);
            if (!names.insert(safe).second)
                throw std::runtime_error("Folder names collide on Windows");
            if (result.size() >= 10000)
                throw std::runtime_error("Transfer has too many items");
            result.push_back(std::move(entry));
        };
        add(root);
        if (!root.directory)
            continue;
        for (auto entry : Files::tree(root.path, root.exported, stop))
        {
            auto prefix = root.path + L"/";
            if (!entry.path.starts_with(prefix))
                throw std::runtime_error("Invalid folder manifest");
            entry.name = root.name + L"/" + entry.path.substr(prefix.size());
            add(std::move(entry));
        }
    }
    return result;
}
} // namespace arcsec
