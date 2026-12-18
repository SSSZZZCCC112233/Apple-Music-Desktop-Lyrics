#pragma once
#include <windows.h>
namespace lyrics {
struct Lifecycle {
    DWORD attached{};
    bool shouldLaunch(DWORD pid) {
        if (!pid)
            attached = 0;
        return pid && pid != attached;
    }
    void started(DWORD pid) { attached = pid; }
};
} // namespace lyrics
