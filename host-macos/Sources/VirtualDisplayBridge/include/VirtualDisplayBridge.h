#pragma once
#include <stdint.h>
// Runtime-checked private CoreGraphics API, isolated from the Swift app.
void *ArcsecCreateDisplay(uint32_t width, uint32_t height, uint32_t frameRate, uint32_t *displayID);
void ArcsecDestroyDisplay(void *display);
