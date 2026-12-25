#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include "../security/device_token.h"
struct Profile {
    std::wstring host;
    unsigned port=47990;
    std::string fingerprint;
    DeviceToken token{};
    bool paired=false, fullscreen=false;
    int resolution = 0;
    unsigned bitrate = 12;
    unsigned frameRate = 90;
    bool swap = false;
    unsigned cursorMode = 1;
};
std::filesystem::path settingsDirectory();
Profile loadProfile(const std::filesystem::path& file = {});
void saveProfile(const Profile&,const std::filesystem::path& file = {});
bool validHost(const std::wstring&);
