#pragma once
#include <cstddef>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

namespace arcsec
{
struct ProcessResult
{
    DWORD code = 1;
    std::string output;
};
class Process
{
  public:
    using Line = std::function<void(std::string)>;
    Process();
    ~Process();
    Process(const Process &) = delete;
    Process &operator=(const Process &) = delete;
    void start(const std::vector<std::wstring> &arguments, Line line = {});
    void startBinary(const std::vector<std::wstring> &arguments);
    void readExact(std::span<std::byte> bytes);
    void write(std::string_view bytes);
    void closeInput();
    bool active() const;
    DWORD wait();
    void stop(HWND window = nullptr);

  private:
    void launch(const std::vector<std::wstring> &arguments, bool binary);
    HANDLE process = nullptr, input = nullptr, output = nullptr;
    std::thread reader;
    mutable std::mutex gate;
};
ProcessResult runProcess(const std::vector<std::wstring> &arguments, std::string_view input = {});
} // namespace arcsec
