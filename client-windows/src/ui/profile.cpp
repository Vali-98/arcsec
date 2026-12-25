#include "profile.h"
#include "../session/frame_rate.h"
#include <algorithm>
#include <cwctype>
#include "../security/secrets_env.h"
namespace {
std::string ascii(const std::wstring& value) {
    std::string result;
    for(auto c:value) { if(c>127)throw std::runtime_error("Invalid credential encoding"); result.push_back(static_cast<char>(c)); }
    return result;
}
}
std::filesystem::path settingsDirectory() {
    wchar_t path[32768]{}; GetEnvironmentVariableW(L"LOCALAPPDATA", path, 32768);
    auto directory = std::filesystem::path(path)/L"Arcsec";
    std::filesystem::create_directories(directory/L"logs"); return directory;
}
Profile loadProfile(const std::filesystem::path& requested) {
    auto file = requested.empty()?settingsDirectory()/L"settings.ini":std::filesystem::absolute(requested); Profile profile;
    wchar_t host[256]{}; GetPrivateProfileStringW(L"connection",L"host",L"",host,256,file.c_str()); profile.host=host;
    profile.port=GetPrivateProfileIntW(L"connection",L"port",47990,file.c_str());
    wchar_t pin[128]{}; GetPrivateProfileStringW(L"connection",L"fingerprint",L"",pin,128,file.c_str());
    for(auto c:std::wstring(pin)) { if(c>127)throw std::runtime_error("Invalid host certificate fingerprint"); profile.fingerprint.push_back(static_cast<char>(c)); }
    wchar_t credential[4096]{}; GetPrivateProfileStringW(L"connection",L"credential",L"",credential,4096,file.c_str());
    auto secretsFile=file.parent_path()/L".env";
    auto secrets=readSecretsEnv(secretsFile);
    auto stored=secrets.find("ARCSEC_DEVICE_CREDENTIAL_DPAPI");
    std::wstring protectedToken;
    if(stored!=secrets.end())protectedToken={stored->second.begin(),stored->second.end()};
    else if(credential[0]) {
        protectedToken=credential;
        secrets["ARCSEC_DEVICE_CREDENTIAL_DPAPI"]=ascii(protectedToken);
        writeSecretsEnv(secretsFile,secrets);
    }
    if(credential[0] && !WritePrivateProfileStringW(L"connection",L"credential",nullptr,file.c_str()))throw std::runtime_error("Cannot remove migrated credential from settings");
    if(!protectedToken.empty() && profile.fingerprint.size()==64)try { profile.token=unprotectDeviceToken(protectedToken); profile.paired=true; }catch(...){}
    profile.resolution=std::clamp(int(GetPrivateProfileIntW(L"stream",L"resolution",0,file.c_str())),0,5);
    profile.bitrate=std::clamp(GetPrivateProfileIntW(L"stream",L"bitrate",12,file.c_str()),2u,100u);
    profile.frameRate=GetPrivateProfileIntW(L"stream",L"fps",90,file.c_str());
    if(!validFrameRate(profile.frameRate))profile.frameRate=90;
    profile.swap=GetPrivateProfileIntW(L"input",L"swap",0,file.c_str()) != 0;
    profile.cursorMode=std::clamp(GetPrivateProfileIntW(L"input",L"cursor",1,file.c_str()),0u,2u);
    profile.fullscreen=GetPrivateProfileIntW(L"stream",L"fullscreen",0,file.c_str())!=0;
    return profile;
}
void saveProfile(const Profile& profile,const std::filesystem::path& requested) {
    auto file=requested.empty()?settingsDirectory()/L"settings.ini":std::filesystem::absolute(requested);
    WritePrivateProfileStringW(L"connection",L"host",profile.host.c_str(),file.c_str());
    WritePrivateProfileStringW(L"connection",L"port",std::to_wstring(profile.port).c_str(),file.c_str());
    WritePrivateProfileStringW(L"connection",L"fingerprint",std::wstring(profile.fingerprint.begin(),profile.fingerprint.end()).c_str(),file.c_str());
    if(profile.paired) {
        auto envFile=file.parent_path()/L".env";
        auto secrets=readSecretsEnv(envFile);
        auto encrypted=protectDeviceToken(profile.token);
        secrets["ARCSEC_DEVICE_CREDENTIAL_DPAPI"]=ascii(encrypted);
        writeSecretsEnv(envFile,secrets);
    }
    if(!WritePrivateProfileStringW(L"connection",L"credential",nullptr,file.c_str()))throw std::runtime_error("Cannot remove legacy credential from settings");
    WritePrivateProfileStringW(L"stream",L"resolution",std::to_wstring(profile.resolution).c_str(),file.c_str());
    WritePrivateProfileStringW(L"stream",L"bitrate",std::to_wstring(profile.bitrate).c_str(),file.c_str());
    WritePrivateProfileStringW(L"stream",L"fps",std::to_wstring(profile.frameRate).c_str(),file.c_str());
    WritePrivateProfileStringW(L"input",L"swap",profile.swap?L"1":L"0",file.c_str());
    WritePrivateProfileStringW(L"input",L"cursor",std::to_wstring(profile.cursorMode).c_str(),file.c_str());
    WritePrivateProfileStringW(L"stream",L"fullscreen",profile.fullscreen?L"1":L"0",file.c_str());
}
bool validHost(const std::wstring& host) {
    if (host.empty() || host.size()>200 || host[0]==L'-') return false;
    return std::all_of(host.begin(),host.end(),[](wchar_t c) { return c<128 && (iswalnum(c) || std::wstring(L"_.@:-").find(c)!=std::wstring::npos); });
}
