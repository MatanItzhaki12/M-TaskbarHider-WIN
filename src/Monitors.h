// Monitor enumeration with stable hardware identifiers.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

struct MonitorInfo {
    HMONITOR handle = nullptr;
    RECT bounds{};
    RECT work{};
    bool primary = false;
    int number = 0;              // 1-based, ordered left-to-right then top-to-bottom
    std::wstring gdiName;        // \\.\DISPLAY1
    std::wstring deviceId;       // monitor device path, unique per monitor + connector
    std::wstring modelKey;       // EDID "MMMM:PPPP" (manufacturer:product), empty if unknown
    std::wstring friendlyName;   // e.g. "DELL U2720Q"

    std::wstring Label() const;       // "1 - DELL U2720Q"
    std::wstring Resolution() const;  // "2560 x 1440"
};

std::vector<MonitorInfo> EnumerateMonitors();
