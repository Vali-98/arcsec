#pragma once
#include <functional>
#include <string>
#include <vector>
#include <windows.h>

namespace arcsec
{
class FolderDropTarget
{
  public:
    FolderDropTarget(HWND window, std::function<bool(POINT)> accepts,
                     std::function<void(std::vector<std::wstring>)> files);
    ~FolderDropTarget();

  private:
    HWND window;
    bool initialized = false;
};
} // namespace arcsec
