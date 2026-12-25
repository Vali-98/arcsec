#pragma once
#include <windows.h>
#include <d3d11.h>
#include <mfobjects.h>
#include <memory>
#include <string>
class Renderer {
public:
    explicit Renderer(HWND);
    ~Renderer();
    ID3D11Device* device() const;
    void resetFormat();
    bool waitForFrame(DWORD timeout);
    bool render(IMFSample*, unsigned width, unsigned height, const std::string& snapshot);
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
