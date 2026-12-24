#pragma once
#include "transport/connection.h"
#include "ui/profile.h"
#include <string>
#include <vector>

namespace arcsec
{
struct Settings
{
    Profile stream;
    std::wstring name = L"Mac";
    bool background = false, unifiedSwitcher = false, directDrops = false, transferToasts = true,
         switcherList = false;
    double buttonX = .92, buttonY = .04;
    static Settings load();
    void save() const;
    void saveOptions() const;
    ConnectionOptions connection(unsigned role = 0) const;
};
std::vector<unsigned> bitrates();
bool startupEnabled();
void setStartup(bool enabled);
} // namespace arcsec
