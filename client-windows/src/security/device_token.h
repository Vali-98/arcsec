#pragma once
#include <array>
#include <string>
using DeviceToken=std::array<unsigned char,32>;
DeviceToken newDeviceToken();
std::wstring protectDeviceToken(const DeviceToken&);
DeviceToken unprotectDeviceToken(const std::wstring&);
