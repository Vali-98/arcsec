#pragma once
#include <chrono>
#include <cstdint>
inline uint32_t inputClockMicroseconds(){return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
