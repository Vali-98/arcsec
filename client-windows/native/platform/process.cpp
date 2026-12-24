#include "process.h"
#include "apartment.h"
#include "text.h"
#include <algorithm>
#include <stdexcept>

namespace arcsec
{
namespace
{
class Handle
{
  public:
    HANDLE value = nullptr;
    ~Handle()
    {
        if (value && value != INVALID_HANDLE_VALUE)
            CloseHandle(value);
    }
    HANDLE release()
    {
        auto result = value;
        value = nullptr;
        return result;
    }
};
class Attributes
{
  public:
    std::vector<std::byte> storage;
    LPPROC_THREAD_ATTRIBUTE_LIST value = nullptr;
    Attributes()
    {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        storage.resize(size);
        value = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(value, 1, 0, &size))
            throw std::runtime_error("Cannot initialize helper handles");
    }
    ~Attributes()
    {
        DeleteProcThreadAttributeList(value);
    }
};
} // namespace
Process::Process() = default;
Process::~Process()
{
    stop();
    if (reader.joinable())
        reader.join();
    if (output)
        CloseHandle(output);
    if (process)
        CloseHandle(process);
}
void Process::launch(const std::vector<std::wstring> &arguments, bool binary)
{
    if (process)
        throw std::runtime_error("Process already started");
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    Handle childInput, childOutput, parentInput, parentOutput, childError;
    if (!CreatePipe(&childInput.value, &parentInput.value, &security, 0) ||
        !CreatePipe(&parentOutput.value, &childOutput.value, &security, 0))
        throw std::runtime_error("Cannot create helper pipes");
    if (!SetHandleInformation(parentInput.value, HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(parentOutput.value, HANDLE_FLAG_INHERIT, 0))
        throw std::runtime_error("Cannot isolate helper pipes");
    HANDLE errorOutput = childOutput.value;
    if (binary)
    {
        childError.value = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                                       OPEN_EXISTING, 0, nullptr);
        if (childError.value == INVALID_HANDLE_VALUE)
            throw std::runtime_error("Cannot initialize helper diagnostics");
        errorOutput = childError.value;
    }
    Attributes attributes;
    HANDLE handles[]{childInput.value, childOutput.value, errorOutput};
    if (!UpdateProcThreadAttribute(attributes.value, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles,
                                   sizeof(HANDLE) * (binary ? 3 : 2), nullptr, nullptr))
        throw std::runtime_error("Cannot isolate helper handles");
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = childInput.value;
    startup.StartupInfo.hStdOutput = childOutput.value;
    startup.StartupInfo.hStdError = errorOutput;
    startup.lpAttributeList = attributes.value;
    auto path = executable();
    auto command = quoteArgument(path);
    for (const auto &arg : arguments)
        command += L" " + quoteArgument(arg);
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                        &startup.StartupInfo, &child))
        throw std::runtime_error("Cannot start Arcsec helper");
    process = child.hProcess;
    CloseHandle(child.hThread);
    input = parentInput.release();
    output = parentOutput.release();
}
void Process::start(const std::vector<std::wstring> &arguments, Line line)
{
    launch(arguments, false);
    reader = std::thread([this, line = std::move(line)] {
        try
        {
            Apartment apartment;
            char bytes[4096];
            DWORD size = 0;
            std::string pending;
            while (ReadFile(output, bytes, sizeof(bytes), &size, nullptr) && size)
            {
                pending.append(bytes, size);
                size_t end;
                while ((end = pending.find('\n')) != std::string::npos)
                {
                    auto value = pending.substr(0, end);
                    pending.erase(0, end + 1);
                    if (!value.empty() && value.back() == '\r')
                        value.pop_back();
                    if (line)
                        line(std::move(value));
                }
                if (pending.size() > 1024 * 1024)
                    pending.clear();
            }
            if (!pending.empty() && line)
                line(std::move(pending));
        }
        catch (...)
        {
            log(L"Helper output processing failed");
        }
    });
}
void Process::startBinary(const std::vector<std::wstring> &arguments)
{
    launch(arguments, true);
}
void Process::readExact(std::span<std::byte> bytes)
{
    while (!bytes.empty())
    {
        DWORD size = 0;
        if (!ReadFile(output, bytes.data(), static_cast<DWORD>(std::min<size_t>(bytes.size(), 65536)), &size,
                      nullptr) ||
            !size)
            throw std::runtime_error("Host file connection closed");
        bytes = bytes.subspan(size);
    }
}
void Process::write(std::string_view bytes)
{
    std::lock_guard lock(gate);
    if (!input)
        throw std::runtime_error("Helper input closed");
    while (!bytes.empty())
    {
        DWORD size = 0;
        if (!WriteFile(input, bytes.data(), static_cast<DWORD>(std::min<size_t>(bytes.size(), 65536)), &size,
                       nullptr) ||
            !size)
            throw std::runtime_error("Cannot write helper input");
        bytes.remove_prefix(size);
    }
}
void Process::closeInput()
{
    std::lock_guard lock(gate);
    if (input)
    {
        CloseHandle(input);
        input = nullptr;
    }
}
bool Process::active() const
{
    return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
}
DWORD Process::wait()
{
    if (!process)
        return 1;
    WaitForSingleObject(process, INFINITE);
    if (reader.joinable())
        reader.join();
    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    return code;
}
void Process::stop(HWND window)
{
    // End the child first: a writer may be blocked while holding the input lock.
    if (active())
    {
        if (window)
            PostMessageW(window, WM_CLOSE, 0, 0);
        if (!window || WaitForSingleObject(process, 1500) == WAIT_TIMEOUT)
        {
            TerminateProcess(process, 1);
            WaitForSingleObject(process, 3000);
        }
    }
    closeInput();
}
ProcessResult runProcess(const std::vector<std::wstring> &arguments, std::string_view input)
{
    ProcessResult result;
    Process child;
    child.start(arguments, [&](std::string line) {
        if (line.rfind("DESKTOP_EVENT=", 0) != 0 && result.output.size() < 1024 * 1024)
            result.output += line + '\n';
    });
    if (!input.empty())
        child.write(input);
    child.closeInput();
    result.code = child.wait();
    return result;
}
} // namespace arcsec
