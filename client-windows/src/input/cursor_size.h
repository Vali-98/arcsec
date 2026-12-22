#pragma once
#include <algorithm>
#include <cmath>

enum class CursorMode : unsigned { host, client, scaled };
struct CursorSize { unsigned width, height, x, y; };

inline CursorSize cursorSize(unsigned width, unsigned height, unsigned x, unsigned y,
    CursorMode mode, unsigned videoWidth, unsigned videoHeight,
    unsigned clientWidth, unsigned clientHeight, unsigned systemSize) {
    double scale = 1;
    if (mode == CursorMode::client)
        scale = double((std::max)(1u, systemSize)) / (std::max)(width, height);
    else if (mode == CursorMode::scaled && videoWidth && videoHeight && clientWidth && clientHeight)
        scale = (std::min)(double(clientWidth) / videoWidth, double(clientHeight) / videoHeight);
    scale = (std::min)(scale, 256.0 / (std::max)(width, height));
    auto scaled = [scale](unsigned value) { return (std::max)(1u, unsigned(std::lround(value * scale))); };
    auto w = scaled(width), h = scaled(height);
    return {w, h, (std::min)(w - 1, unsigned(std::lround(double(x) * w / width))),
        (std::min)(h - 1, unsigned(std::lround(double(y) * h / height)))};
}
