#pragma once
#include <windows.h>
#include <atomic>
#include "window_messages.h"

namespace arcsec
{
inline uint64_t newDragLease()
{
    static std::atomic<uint64_t> next = 0;
    return ++next;
}
inline bool setDragGuard(HWND video, unsigned command, uint64_t lease)
{
    DWORD_PTR ignored = 0;
    return SendMessageTimeoutW(video, Messages::dragGuard, command, static_cast<LPARAM>(lease),
                               SMTO_ABORTIFHUNG, 250, &ignored) != 0;
}
inline void finishDragGuard(HWND video, uint64_t lease)
{
    if (lease)
        PostMessageW(video, Messages::dragGuard, 0, static_cast<LPARAM>(lease));
}
} // namespace arcsec
