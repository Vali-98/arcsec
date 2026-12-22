#pragma once
#include <windows.h>
#include <array>
#include <vector>
// Track only modifier downs actually delivered to Windows, so capture cleanup
// cannot synthesize releases for unrelated keys in other applications.
class LocalModifiers {
public:
    void passed(unsigned key, bool down) { if (key < state.size()) state[key] = down; }
    std::vector<unsigned> takeReleases() {
        std::vector<unsigned> releases;
        for (unsigned key : {VK_LCONTROL,VK_RCONTROL,VK_LSHIFT,VK_RSHIFT,VK_LMENU,VK_RMENU,VK_LWIN,VK_RWIN})
            if (state[key]) { releases.push_back(key); state[key] = false; }
        return releases;
    }
private:
    std::array<bool,256> state{};
};
