#include "files.h"
#include "platform/process.h"
#include "platform/text.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <fstream>

namespace arcsec
{
namespace
{
constexpr uint64_t maximum = 2ull * 1024 * 1024 * 1024;
class Channel
{
  public:
    explicit Channel(std::stop_token cancel, DWORD idleTimeout = 30000) : idleTimeout(idleTimeout)
    {
        if (cancel.stop_requested())
            throw std::runtime_error("Copy canceled");
        child.startBinary({L"--files"});
        activity = GetTickCount64();
        cancellation =
            std::make_unique<std::stop_callback<std::function<void()>>>(cancel, [this] { child.stop(); });
        timer = std::jthread([this](std::stop_token stop) {
            std::mutex gate;
            std::unique_lock lock(gate);
            std::condition_variable_any wake;
            while (!stop.stop_requested())
            {
                wake.wait_for(lock, stop, std::chrono::seconds(1), [] { return false; });
                if (!stop.stop_requested() && GetTickCount64() - activity.load() > this->idleTimeout)
                {
                    child.stop();
                    break;
                }
            }
        });
        std::array<std::byte, 4> magic;
        child.readExact(magic);
        if (std::string_view(reinterpret_cast<char *>(magic.data()), 4) != "ARCF")
            throw std::runtime_error("Invalid host file connection");
    }
    ~Channel()
    {
        timer.request_stop();
        if (timer.joinable())
            timer.join();
        cancellation.reset();
        child.stop();
    }
    void write(std::string_view bytes)
    {
        if (bytes.empty() || bytes.size() > 65536)
            throw std::runtime_error("Choose fewer items for this operation");
        auto length = static_cast<uint32_t>(bytes.size());
        char header[]{static_cast<char>(length >> 24), static_cast<char>(length >> 16),
                      static_cast<char>(length >> 8), static_cast<char>(length)};
        child.write(std::string_view(header, 4));
        child.write(bytes);
        activity = GetTickCount64();
    }
    std::string read()
    {
        std::array<std::byte, 4> header;
        child.readExact(header);
        uint32_t size = 0;
        for (auto value : header)
            size = (size << 8) | std::to_integer<unsigned char>(value);
        if (!size || size > 4 * 1024 * 1024)
            throw std::runtime_error("Invalid host file response size");
        std::string bytes(size, '\0');
        child.readExact(std::as_writable_bytes(std::span(bytes.data(), bytes.size())));
        activity = GetTickCount64();
        return bytes;
    }
    void request(const Json &value)
    {
        write(value.encode());
    }
    void end()
    {
        child.closeInput();
    }
    Json reply()
    {
        auto value = Json::parse(read());
        if (!value.at(L"ok").boolean())
            throw std::runtime_error(value.has(L"error") ? utf8(value.at(L"error").text())
                                                         : "File operation failed");
        return value;
    }

  private:
    Process child;
    DWORD idleTimeout;
    std::atomic<ULONGLONG> activity = 0;
    std::unique_ptr<std::stop_callback<std::function<void()>>> cancellation;
    std::jthread timer;
};
uint64_t fileSize(const Json &value)
{
    auto size = value.number();
    if (!std::isfinite(size) || size < 0 || size > static_cast<double>(maximum) || std::floor(size) != size)
        throw std::runtime_error("Invalid file size");
    return static_cast<uint64_t>(size);
}
std::vector<FileEntry> entries(const Json &reply, bool exported)
{
    std::vector<FileEntry> result;
    for (const auto &item : reply.at(L"entries").items())
    {
        auto name = item.at(L"name").text(), path = item.at(L"path").text();
        if (name.empty() || name.size() > 32767 || path.size() > 32767)
            throw std::runtime_error("Invalid file entry");
        result.push_back({std::move(name), std::move(path), item.at(L"directory").boolean(), exported,
                          fileSize(item.at(L"size"))});
    }
    return result;
}
} // namespace
Json fileRequest(std::wstring_view operation, std::wstring_view path)
{
    return Json::object().set(L"operation", Json::string(operation)).set(L"path", Json::string(path));
}
Json Files::command(const Json &request, std::stop_token cancel)
{
    Channel channel(cancel, 6000);
    channel.request(request);
    channel.end();
    return channel.reply();
}
std::vector<FileEntry> Files::list(std::wstring_view path, std::stop_token cancel)
{
    auto result = entries(command(fileRequest(L"list", path), cancel), false);
    std::sort(result.begin(), result.end(), [](const FileEntry &a, const FileEntry &b) {
        if (a.directory != b.directory)
            return a.directory;
        return CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    return result;
}
std::vector<FileEntry> Files::tree(std::wstring_view path, bool exported, std::stop_token cancel)
{
    return entries(command(fileRequest(exported ? L"export-tree" : L"tree", path), cancel), exported);
}
void Files::openFolder(std::wstring_view path, std::stop_token cancel)
{
    command(fileRequest(L"open-folder", path), cancel);
}
void Files::createFolder(std::wstring_view path, std::stop_token cancel, std::wstring_view operation)
{
    command(fileRequest(operation, path), cancel);
}
void Files::upload(std::wstring_view path, const std::filesystem::path &source, std::stop_token cancel,
                   Progress progress, std::wstring_view operation)
{
    auto total = std::filesystem::file_size(source);
    if (total > maximum)
        throw std::runtime_error("Only files up to 2 GB can be uploaded");
    std::ifstream input(source, std::ios::binary);
    if (!input)
        throw std::runtime_error("Cannot open file for copying");
    Channel channel(cancel);
    channel.request(fileRequest(operation, path).set(L"size", Json::number(static_cast<double>(total))));
    channel.reply();
    if (progress)
        progress(0, total);
    std::array<char, 65536> buffer;
    uint64_t copied = 0;
    while (copied < total)
    {
        if (cancel.stop_requested())
            throw std::runtime_error("Copy canceled");
        auto count = static_cast<std::streamsize>(std::min<uint64_t>(buffer.size(), total - copied));
        input.read(buffer.data(), count);
        if (input.gcount() != count)
            throw std::runtime_error("File changed during copying");
        channel.write({buffer.data(), static_cast<size_t>(count)});
        copied += count;
        if (progress)
            progress(copied, total);
    }
    channel.end();
    channel.reply();
}
void Files::download(std::wstring_view path, const std::filesystem::path &destination, std::stop_token cancel,
                     Progress progress, std::wstring_view operation)
{
    Channel channel(cancel);
    channel.request(fileRequest(operation, path));
    channel.end();
    uint64_t total = fileSize(channel.reply().at(L"size")), copied = 0;
    if (progress)
        progress(0, total);
    GUID identifier{};
    check(CoCreateGuid(&identifier), "Cannot prepare copy");
    wchar_t suffix[40];
    StringFromGUID2(identifier, suffix, 40);
    auto temporary = destination;
    temporary += std::wstring(L".arcsec-") + suffix;
    HANDLE output =
        CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (output == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot create destination file");
    try
    {
        while (copied < total)
        {
            if (cancel.stop_requested())
                throw std::runtime_error("Copy canceled");
            auto bytes = channel.read();
            if (bytes.size() > total - copied)
                throw std::runtime_error("Invalid download chunk");
            DWORD written = 0;
            if (!WriteFile(output, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) ||
                written != bytes.size())
                throw std::runtime_error("Cannot write destination file");
            copied += bytes.size();
            if (progress)
                progress(copied, total);
        }
        if (!FlushFileBuffers(output))
            throw std::runtime_error("Cannot save destination file");
        CloseHandle(output);
        output = INVALID_HANDLE_VALUE;
        if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot finish copy");
    }
    catch (...)
    {
        if (output != INVALID_HANDLE_VALUE)
            CloseHandle(output);
        DeleteFileW(temporary.c_str());
        throw;
    }
}
} // namespace arcsec
