#include "json.h"
#include "text.h"
#include <cmath>
#include <roapi.h>
#include <stdexcept>
#include <wrl/wrappers/corewrappers.h>

namespace arcsec
{
namespace
{
using namespace ABI::Windows::Data::Json;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
using Microsoft::WRL::Wrappers::HStringReference;
ComPtr<IJsonValueStatics> factory()
{
    ComPtr<IJsonValueStatics> result;
    check(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Data_Json_JsonValue).Get(),
                                 IID_PPV_ARGS(&result)),
          "Cannot initialize JSON");
    return result;
}
HString hstring(std::wstring_view value)
{
    HString result;
    check(result.Set(value.data(), static_cast<UINT32>(value.size())), "Cannot create JSON string");
    return result;
}
std::wstring textValue(const HString &value)
{
    UINT32 length = 0;
    auto text = value.GetRawBuffer(&length);
    return {text, length};
}
using JsonVector = ABI::Windows::Foundation::Collections::IVector<IJsonValue *>;
} // namespace
Json Json::parse(std::string_view input)
{
    if (input.empty() || input.size() > 4 * 1024 * 1024)
        throw std::runtime_error("Invalid JSON response size");
    auto text = wide(input);
    Json result;
    check(factory()->Parse(hstring(text).Get(), &result.value), "Invalid JSON response");
    return result;
}
Json Json::object()
{
    return parse("{}");
}
Json Json::array()
{
    return parse("[]");
}
Json Json::string(std::wstring_view input)
{
    Json result;
    check(factory()->CreateStringValue(hstring(input).Get(), &result.value), "Cannot create JSON string");
    return result;
}
Json Json::number(double input)
{
    if (!std::isfinite(input))
        throw std::runtime_error("Invalid JSON number");
    Json result;
    check(factory()->CreateNumberValue(input, &result.value), "Cannot create JSON number");
    return result;
}
Json Json::boolean(bool input)
{
    Json result;
    check(factory()->CreateBooleanValue(input, &result.value), "Cannot create JSON boolean");
    return result;
}
std::string Json::encode() const
{
    HString result;
    check(value->Stringify(result.GetAddressOf()), "Cannot encode JSON");
    return utf8(textValue(result));
}
Json Json::at(std::wstring_view key) const
{
    ComPtr<IJsonObject> object;
    check(value->GetObject(&object), "Expected JSON object");
    Json result;
    check(object->GetNamedValue(hstring(key).Get(), &result.value), "Missing JSON property");
    return result;
}
bool Json::has(std::wstring_view key) const
{
    ComPtr<IJsonObject> object;
    check(value->GetObject(&object), "Expected JSON object");
    ComPtr<ABI::Windows::Foundation::Collections::IMap<HSTRING, IJsonValue *>> map;
    check(object.As(&map), "Cannot read JSON properties");
    ::boolean present = false;
    check(map->HasKey(hstring(key).Get(), &present), "Cannot read JSON property");
    return present != 0;
}
std::wstring Json::text() const
{
    HString result;
    check(value->GetString(result.GetAddressOf()), "Expected JSON string");
    return textValue(result);
}
double Json::number() const
{
    double result = 0;
    check(value->GetNumber(&result), "Expected JSON number");
    return result;
}
bool Json::boolean() const
{
    ::boolean result = 0;
    check(value->GetBoolean(&result), "Expected JSON boolean");
    return result != 0;
}
std::vector<Json> Json::items() const
{
    ComPtr<IJsonArray> array;
    check(value->GetArray(&array), "Expected JSON array");
    ComPtr<JsonVector> vector;
    check(array.As(&vector), "Cannot read JSON array");
    UINT32 count = 0;
    check(vector->get_Size(&count), "Cannot read JSON array size");
    if (count > 10000)
        throw std::runtime_error("Response contains too many items");
    std::vector<Json> result;
    result.reserve(count);
    for (UINT32 index = 0; index < count; ++index)
    {
        Json item;
        check(vector->GetAt(index, &item.value), "Invalid JSON array item");
        result.push_back(std::move(item));
    }
    return result;
}
Json &Json::set(std::wstring_view key, const Json &item)
{
    ComPtr<IJsonObject> object;
    check(value->GetObject(&object), "Expected JSON object");
    check(object->SetNamedValue(hstring(key).Get(), item.value.Get()), "Cannot set JSON property");
    return *this;
}
Json &Json::append(const Json &item)
{
    ComPtr<IJsonArray> array;
    check(value->GetArray(&array), "Expected JSON array");
    ComPtr<JsonVector> vector;
    check(array.As(&vector), "Cannot update JSON array");
    check(vector->Append(item.value.Get()), "Cannot append JSON item");
    return *this;
}
} // namespace arcsec
