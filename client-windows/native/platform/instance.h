#pragma once
#include <functional>
#include <thread>
#include <windows.h>

namespace arcsec
{
class SingleInstance
{
  public:
    explicit SingleInstance(bool activateExisting);
    ~SingleInstance();
    SingleInstance(const SingleInstance &) = delete;
    SingleInstance &operator=(const SingleInstance &) = delete;
    bool primary() const
    {
        return owned;
    }
    void listen(std::function<void()> activate);

  private:
    HANDLE mutex = nullptr, activation = nullptr, shutdown = nullptr;
    bool owned = false;
    std::thread worker;
};
} // namespace arcsec
