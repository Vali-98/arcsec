#pragma once
#include <string>
#include <string_view>
#include <vector>
#include <windows.data.json.h>
#include <wrl/client.h>

namespace arcsec
{
// Windows' JSON runtime keeps parsing and escaping out of the protocol code.
class Json
{
  public:
    static Json parse(std::string_view utf8);
    static Json object();
    static Json array();
    static Json string(std::wstring_view value);
    static Json number(double value);
    static Json boolean(bool value);
    std::string encode() const;
    Json at(std::wstring_view key) const;
    bool has(std::wstring_view key) const;
    std::wstring text() const;
    double number() const;
    bool boolean() const;
    std::vector<Json> items() const;
    Json &set(std::wstring_view key, const Json &item);
    Json &append(const Json &item);

  private:
    Microsoft::WRL::ComPtr<ABI::Windows::Data::Json::IJsonValue> value;
};
} // namespace arcsec
