#include "device_token.h"
#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <stdexcept>
#include <vector>
DeviceToken newDeviceToken() {
    DeviceToken token{};
    if(BCryptGenRandom(nullptr,token.data(),static_cast<ULONG>(token.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)throw std::runtime_error("Cannot create device credential");
    return token;
}
std::wstring protectDeviceToken(const DeviceToken& token) {
    DATA_BLOB input{static_cast<DWORD>(token.size()),const_cast<BYTE*>(token.data())},output{};
    if(!CryptProtectData(&input,L"ARCSEC device credential",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output))throw std::runtime_error("Cannot protect device credential");
    DWORD size=0; CryptBinaryToStringW(output.pbData,output.cbData,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,nullptr,&size);
    std::wstring encoded(size,L'\0');
    bool okay=CryptBinaryToStringW(output.pbData,output.cbData,CRYPT_STRING_BASE64|CRYPT_STRING_NOCRLF,encoded.data(),&size)!=0;
    LocalFree(output.pbData);
    if(!okay)throw std::runtime_error("Cannot encode protected credential");
    if(!encoded.empty() && encoded.back()==L'\0')encoded.pop_back(); return encoded;
}
DeviceToken unprotectDeviceToken(const std::wstring& encoded) {
    DWORD size=0;
    if(!CryptStringToBinaryW(encoded.c_str(),0,CRYPT_STRING_BASE64,nullptr,&size,nullptr,nullptr))throw std::runtime_error("Invalid saved credential");
    std::vector<BYTE> bytes(size);
    if(!CryptStringToBinaryW(encoded.c_str(),0,CRYPT_STRING_BASE64,bytes.data(),&size,nullptr,nullptr))throw std::runtime_error("Invalid saved credential");
    DATA_BLOB input{size,bytes.data()},output{};
    if(!CryptUnprotectData(&input,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&output))throw std::runtime_error("Pair this Windows account with the host again");
    DeviceToken token{};
    bool valid=output.cbData==token.size();
    if(valid)memcpy(token.data(),output.pbData,token.size());
    SecureZeroMemory(output.pbData,output.cbData); LocalFree(output.pbData);
    if(!valid)throw std::runtime_error("Invalid saved device credential"); return token;
}
