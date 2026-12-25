#pragma once
#include <windows.h>
namespace arcsec::launcher_detail
{
constexpr UINT eventMessage = WM_APP + 90;
enum Action
{
    connectionNav = 1,
    settingsNav,
    expand,
    connectAction,
    dismissError,
    closeMenu,
    menuHandle,
    pairAction,
    refreshConnection,
    developmentNav,
    cursorHost = 20,
    cursorClient,
    cursorScaled,
    backgroundOption = 30,
    startupOption,
    unifiedOption,
    dropsOption,
    toastsOption,
    layoutOption,
    openLogs,
    swapOption,
    fullscreenOption
};
enum Field
{
    nameField = 101,
    hostField,
    portField,
    resolutionField,
    bitrateField,
    fpsField,
    pairField
};
constexpr float rail = 76, margin = 34;
} // namespace arcsec::launcher_detail
