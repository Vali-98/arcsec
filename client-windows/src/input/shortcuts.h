#pragma once
#include <windows.h>
enum class LocalShortcut { none, fullscreen, immersive, disconnect };
inline LocalShortcut localShortcut(unsigned vk,unsigned scan,bool ctrl,bool shift,bool alt,bool win) {
    if(win)return LocalShortcut::none;
    if(ctrl && alt && !shift && (vk==VK_OEM_3 || (scan&255)==0x29))return LocalShortcut::disconnect;
    if(alt)return LocalShortcut::none;
    if(vk==VK_F11 && !ctrl && !shift)return LocalShortcut::fullscreen;
    if(!ctrl || !shift)return LocalShortcut::none;
    if(vk=='I')return LocalShortcut::immersive;
    // OEM virtual keys change with keyboard layout; the physical grave key is 0x29.
    return LocalShortcut::none;
}
