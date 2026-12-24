#pragma once
#include "platform/json.h"
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace arcsec
{
class Desktop
{
  public:
    explicit Desktop(std::function<void(std::wstring)> error);
    ~Desktop();
    void command(const Json &request, bool reportError = true);
    void preferences(bool unified, bool drops);
    static Json decodeEvent(std::string_view base64);
    static bool openLink(std::wstring_view url);

  private:
    struct Request
    {
        std::string json;
        bool reportError;
    };
    std::function<void(std::wstring)> error;
    std::jthread worker;
    std::mutex gate;
    std::condition_variable_any ready;
    std::deque<Request> queue;
};
} // namespace arcsec
