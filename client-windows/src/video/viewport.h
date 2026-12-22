#pragma once
#include <windows.h>
#include <algorithm>
inline RECT videoViewport(unsigned w, unsigned h, unsigned videoWidth = 1920, unsigned videoHeight = 1080) {
    float scale = (std::min)(float(w) / videoWidth, float(h) / videoHeight);
    LONG rw = static_cast<LONG>(videoWidth * scale), rh = static_cast<LONG>(videoHeight * scale);
    return {(LONG(w)-rw)/2, (LONG(h)-rh)/2, (LONG(w)+rw)/2, (LONG(h)+rh)/2};
}
