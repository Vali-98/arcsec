#pragma once
#include <windows.h>

// The video HWND belongs to the stream process. Register its OLE receiver there
// and forward bounded drag packets to the launcher-owned parent HWND.
class FileDropReceiver {
public:
    explicit FileDropReceiver(HWND);
    ~FileDropReceiver();
    static void revoke(HWND);
    static int runProbe(HWND parent);
    FileDropReceiver(const FileDropReceiver&)=delete;
    FileDropReceiver& operator=(const FileDropReceiver&)=delete;
private:
    HWND window;
    bool initialized=false,registered=false;
};
