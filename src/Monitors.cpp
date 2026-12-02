#include "Monitors.h"

#include <algorithm>
#include <map>

namespace {

struct TargetInfo {
    std::wstring devicePath;
    std::wstring friendlyName;
    std::wstring modelKey;
};

std::wstring Hex4(UINT value) {
    static const wchar_t digits[] = L"0123456789ABCDEF";
    std::wstring s(4, L'0');
    for (int i = 3; i >= 0; --i) {
        s[i] = digits[value & 0xF];
        value >>= 4;
    }
    return s;
}

// Maps GDI device names (\\.\DISPLAYn) to the physical monitor behind them,
// using the Connecting and Configuring Displays (CCD) API.
std::map<std::wstring, TargetInfo> QueryTargets() {
    std::map<std::wstring, TargetInfo> result;
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) !=
            ERROR_SUCCESS) {
            return result;
        }
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        LONG status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(),
                                         &modeCount, modes.data(), nullptr);
        if (status == ERROR_INSUFFICIENT_BUFFER) continue;  // topology changed, retry
        if (status != ERROR_SUCCESS) return result;
        paths.resize(pathCount);

        for (const auto& path : paths) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
            source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            source.header.size = sizeof(source);
            source.header.adapterId = path.sourceInfo.adapterId;
            source.header.id = path.sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) continue;

            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            target.header.size = sizeof(target);
            target.header.adapterId = path.targetInfo.adapterId;
            target.header.id = path.targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS) continue;

            const std::wstring gdi = source.viewGdiDeviceName;
            if (result.count(gdi)) continue;  // cloned displays: keep the first target

            TargetInfo info;
            info.devicePath = target.monitorDevicePath;
            info.friendlyName = target.monitorFriendlyDeviceName;
            if (target.flags.edidIdsValid) {
                info.modelKey = Hex4(target.edidManufactureId) + L":" + Hex4(target.edidProductCodeId);
            }
            result[gdi] = info;
        }
        break;
    }
    return result;
}

BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM param) {
    auto* list = reinterpret_cast<std::vector<MonitorInfo>*>(param);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(monitor, &mi)) {
        MonitorInfo info;
        info.handle = monitor;
        info.bounds = mi.rcMonitor;
        info.work = mi.rcWork;
        info.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        info.gdiName = mi.szDevice;
        list->push_back(info);
    }
    return TRUE;
}

std::wstring AdapterMonitorName(const std::wstring& gdiName) {
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof(dd);
    if (EnumDisplayDevicesW(gdiName.c_str(), 0, &dd, 0)) return dd.DeviceString;
    return L"";
}

}  // namespace

std::wstring MonitorInfo::Label() const {
    return std::to_wstring(number) + L" - " + friendlyName;
}

std::wstring MonitorInfo::Resolution() const {
    return std::to_wstring(bounds.right - bounds.left) + L" × " +
           std::to_wstring(bounds.bottom - bounds.top);
}

std::vector<MonitorInfo> EnumerateMonitors() {
    std::vector<MonitorInfo> monitors;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&monitors));

    const auto targets = QueryTargets();
    for (auto& m : monitors) {
        auto it = targets.find(m.gdiName);
        if (it != targets.end()) {
            m.deviceId = it->second.devicePath;
            m.modelKey = it->second.modelKey;
            m.friendlyName = it->second.friendlyName;
        }
        if (m.deviceId.empty()) m.deviceId = m.gdiName;  // best effort fallback
        if (m.friendlyName.empty()) m.friendlyName = AdapterMonitorName(m.gdiName);
        if (m.friendlyName.empty()) m.friendlyName = L"Display";
    }

    std::sort(monitors.begin(), monitors.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
        if (a.bounds.left != b.bounds.left) return a.bounds.left < b.bounds.left;
        return a.bounds.top < b.bounds.top;
    });
    for (size_t i = 0; i < monitors.size(); ++i) monitors[i].number = static_cast<int>(i) + 1;
    return monitors;
}
