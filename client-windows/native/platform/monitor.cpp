#include "monitor.h"
#include "session/frame_rate.h"
#include <cmath>
#include <cwchar>
#include <vector>

namespace arcsec {
unsigned monitorRefreshRate(HWND window){
    MONITORINFOEXW monitor{};monitor.cbSize=sizeof(monitor);
    if(!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor))return 60;
    for(unsigned attempt=0;attempt<3;++attempt){
        UINT32 paths=0,modes=0;
        if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&paths,&modes)!=ERROR_SUCCESS)break;
        std::vector<DISPLAYCONFIG_PATH_INFO> active(paths);
        std::vector<DISPLAYCONFIG_MODE_INFO> settings(modes);
        auto status=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&paths,active.data(),&modes,settings.data(),nullptr);
        if(status==ERROR_INSUFFICIENT_BUFFER)continue;
        if(status!=ERROR_SUCCESS)break;
        for(UINT32 i=0;i<paths;++i){
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;source.header.size=sizeof(source);
            source.header.adapterId=active[i].sourceInfo.adapterId;source.header.id=active[i].sourceInfo.id;
            if(DisplayConfigGetDeviceInfo(&source.header)!=ERROR_SUCCESS||std::wcscmp(source.viewGdiDeviceName,monitor.szDevice)!=0)continue;
            auto rate=active[i].targetInfo.refreshRate;
            if(rate.Denominator){
                auto hz=double(rate.Numerator)/rate.Denominator;
                if(hz>=23.5&&hz<1000.5){auto rounded=static_cast<unsigned>(std::lround(hz));if(validFrameRate(rounded))return rounded;}
            }
        }
        break;
    }
    DEVMODEW mode{};mode.dmSize=sizeof(mode);
    if(EnumDisplaySettingsW(monitor.szDevice,ENUM_CURRENT_SETTINGS,&mode)&&validFrameRate(mode.dmDisplayFrequency))return mode.dmDisplayFrequency;
    return 60;
}
}
