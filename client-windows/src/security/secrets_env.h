#pragma once
#include <filesystem>
#include <map>
#include <string>

std::map<std::string,std::string> readSecretsEnv(const std::filesystem::path& file);
void writeSecretsEnv(const std::filesystem::path& file, const std::map<std::string,std::string>& values);
