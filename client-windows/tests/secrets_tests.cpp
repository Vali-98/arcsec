#include "../src/security/secrets_env.h"
#include "../src/security/device_token.h"
#include "../src/ui/profile.h"
#include <fstream>
#include <iostream>
#include <stdexcept>

void require(bool condition,const char* message) { if(!condition)throw std::runtime_error(message); }
int main() {
    try {
        auto root=std::filesystem::current_path()/(L"secrets-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        std::filesystem::create_directory(root);
        auto settings=root/L"settings.ini",env=root/L".env",bad=root/L"bad.env";
        auto token=newDeviceToken(); auto encrypted=protectDeviceToken(token);
        WritePrivateProfileStringW(L"connection",L"host",L"127.0.0.1",settings.c_str());
        WritePrivateProfileStringW(L"connection",L"fingerprint",std::wstring(64,L'A').c_str(),settings.c_str());
        WritePrivateProfileStringW(L"connection",L"credential",encrypted.c_str(),settings.c_str());
        writeSecretsEnv(env,{{"UNRELATED_VALUE","preserved"}});
        auto profile=loadProfile(settings);
        require(profile.paired && profile.token==token,"Legacy credential migration lost pairing");
        wchar_t legacy[4096]{};
        GetPrivateProfileStringW(L"connection",L"credential",L"",legacy,4096,settings.c_str());
        require(!legacy[0],"Legacy INI still contains credential");
        auto stored=readSecretsEnv(env);
        require(stored.at("UNRELATED_VALUE")=="preserved","Migration lost another env value");
        auto value=stored.at("ARCSEC_DEVICE_CREDENTIAL_DPAPI");
        require(unprotectDeviceToken(std::wstring(value.begin(),value.end()))==token,"Env credential is not valid DPAPI ciphertext");
        saveProfile(profile,settings);
        require(loadProfile(settings).token==token,"Env save/load changed credential");
        for(auto fps:{60u,90u,120u,240u,165u,144u,360u}){profile.frameRate=fps;saveProfile(profile,settings);require(loadProfile(settings).frameRate==fps,"Frame-rate selection did not survive save/load");}
        WritePrivateProfileStringW(L"stream",L"fps",L"1001",settings.c_str());
        require(loadProfile(settings).frameRate==90,"Invalid stored frame rate must use the default");
        stored=readSecretsEnv(env); // DPAPI deliberately produces fresh ciphertext on save.
        bool rejected=false;
        try { writeSecretsEnv(env,{{"BAD","line\nbreak"}}); } catch(...) { rejected=true; }
        require(rejected && readSecretsEnv(env)==stored,"Invalid write damaged the existing env file");
        { std::ofstream file(bad); file<<"DUPLICATE=a\nDUPLICATE=b\n"; }
        rejected=false; try { readSecretsEnv(bad); } catch(...) { rejected=true; }
        require(rejected,"Duplicate secret keys were silently accepted");
        for(auto file:{settings,env,bad})std::filesystem::remove(file);
        std::filesystem::remove(root);
        std::cout<<"Secret migration, DPAPI round trip, preservation, and invalid-file checks passed\n";
        return 0;
    } catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
