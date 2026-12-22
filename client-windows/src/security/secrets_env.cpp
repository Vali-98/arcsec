#include "secrets_env.h"
#include <windows.h>
#include <fstream>
#include <stdexcept>
#include <algorithm>

namespace {
bool validName(const std::string& key) {
    return !key.empty() && key[0]>='A' && key[0]<='Z' && std::all_of(key.begin(),key.end(),[](char c){return (c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';});
}
}
std::map<std::string,std::string> readSecretsEnv(const std::filesystem::path& file) {
    std::map<std::string,std::string> values;
    if(!std::filesystem::exists(file))return values;
    std::ifstream stream(file,std::ios::binary);
    if(!stream)throw std::runtime_error("Cannot read secrets .env file");
    std::string line;
    while(std::getline(stream,line)) {
        if(!line.empty() && line.back()=='\r')line.pop_back();
        if(line.empty() || line[0]=='#')continue;
        auto split=line.find('=');
        if(split==std::string::npos || !validName(line.substr(0,split)))throw std::runtime_error("Invalid secrets .env entry");
        if(!values.emplace(line.substr(0,split),line.substr(split+1)).second)throw std::runtime_error("Duplicate secrets .env entry");
    }
    if(stream.bad())throw std::runtime_error("Cannot read secrets .env file");
    return values;
}
void writeSecretsEnv(const std::filesystem::path& file,const std::map<std::string,std::string>& values) {
    std::filesystem::create_directories(file.parent_path());
    auto temporary=file; temporary+=L".tmp."+std::to_wstring(GetCurrentProcessId());
    try {
        std::ofstream stream(temporary,std::ios::binary|std::ios::trunc);
        if(!stream)throw std::runtime_error("Cannot write secrets .env file");
        stream<<"# Arcsec local secrets. Never commit or share this file.\n";
        for(const auto& [key,value]:values) {
            if(!validName(key) || value.find_first_of("\r\n\0",0,3)!=std::string::npos)throw std::runtime_error("Invalid secrets .env value");
            stream<<key<<'='<<value<<'\n';
        }
        stream.flush(); if(!stream)throw std::runtime_error("Cannot write secrets .env file"); stream.close();
        if(!MoveFileExW(temporary.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot save secrets .env file");
    } catch(...) { std::error_code ignored; std::filesystem::remove(temporary,ignored); throw; }
}
