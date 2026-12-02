#include "Config.h"

#include <shlobj.h>

#include <algorithm>

namespace {

constexpr wchar_t kGeneral[] = L"General";
constexpr wchar_t kMonitors[] = L"Monitors";
constexpr wchar_t kState[] = L"State";

// The *PrivateProfile* APIs only write Unicode if the file already starts
// with a UTF-16 byte order mark, so create it that way.
void EnsureUnicodeFile(const std::wstring& path) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const BYTE bom[2] = {0xFF, 0xFE};
    DWORD written = 0;
    WriteFile(file, bom, sizeof(bom), &written, nullptr);
    CloseHandle(file);
}

std::wstring ReadString(const std::wstring& path, const wchar_t* section, const wchar_t* key) {
    wchar_t buffer[2048] = {};
    GetPrivateProfileStringW(section, key, L"", buffer, ARRAYSIZE(buffer), path.c_str());
    return buffer;
}

int ReadInt(const std::wstring& path, const wchar_t* section, const wchar_t* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, path.c_str()));
}

void WriteString(const std::wstring& path, const wchar_t* section, const wchar_t* key,
                 const std::wstring& value) {
    WritePrivateProfileStringW(section, key, value.c_str(), path.c_str());
}

void WriteInt(const std::wstring& path, const wchar_t* section, const wchar_t* key, int value) {
    WriteString(path, section, key, std::to_wstring(value));
}

TaskbarMode ClampMode(int value, TaskbarMode fallback) {
    if (value < 0 || value > 2) return fallback;
    return static_cast<TaskbarMode>(value);
}

std::wstring MonitorSection(size_t index) { return L"Monitor" + std::to_wstring(index); }

}  // namespace

const wchar_t* ModeName(TaskbarMode mode) {
    switch (mode) {
        case TaskbarMode::Visible: return L"Visible";
        case TaskbarMode::AutoHide: return L"Auto-hide";
        case TaskbarMode::Hidden: return L"Hidden";
    }
    return L"?";
}

std::wstring Hotkey::ToString() const {
    if (!IsSet()) return L"None";
    std::wstring text;
    if (mods & MOD_CONTROL) text += L"Ctrl+";
    if (mods & MOD_ALT) text += L"Alt+";
    if (mods & MOD_SHIFT) text += L"Shift+";
    if (mods & MOD_WIN) text += L"Win+";

    wchar_t name[64] = {};
    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    LONG lparam = static_cast<LONG>(scan << 16);
    // Navigation keys share scan codes with the numpad; mark them as extended.
    switch (vk) {
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR:
        case VK_NEXT: case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN:
            lparam |= 1 << 24;
            break;
        default:
            break;
    }
    if (scan != 0 && GetKeyNameTextW(lparam, name, ARRAYSIZE(name)) > 0) {
        text += name;
    } else {
        text += L"Key " + std::to_wstring(vk);
    }
    return text;
}

std::wstring Config::Directory() {
    std::wstring dir;
    PWSTR roaming = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming))) {
        dir = roaming;
        CoTaskMemFree(roaming);
    }
    dir += L"\\M-TaskbarHider";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring Config::FilePath() { return Directory() + L"\\settings.ini"; }

void Config::Load() {
    const std::wstring path = FilePath();

    panicHotkey.vk = ReadInt(path, kGeneral, L"PanicHotkeyVk", panicHotkey.vk);
    panicHotkey.mods = ReadInt(path, kGeneral, L"PanicHotkeyMods", panicHotkey.mods);
    toggleHotkey.vk = ReadInt(path, kGeneral, L"ToggleHotkeyVk", toggleHotkey.vk);
    toggleHotkey.mods = ReadInt(path, kGeneral, L"ToggleHotkeyMods", toggleHotkey.mods);
    startWithWindows = ReadInt(path, kGeneral, L"StartWithWindows", 0) != 0;
    startupMethod = ReadInt(path, kGeneral, L"StartupMethod", 0) == 1 ? StartupMethod::ScheduledTask
                                                                         : StartupMethod::RunKey;
    trayHintShown = ReadInt(path, kGeneral, L"TrayHintShown", 0) != 0;
    primaryWarningShown = ReadInt(path, kGeneral, L"PrimaryWarningShown", 0) != 0;
    autoUpdate = ReadInt(path, kGeneral, L"AutoUpdate", 1) != 0;

    rules.clear();
    const int count = std::clamp(ReadInt(path, kMonitors, L"Count", 0), 0, 64);
    for (int i = 0; i < count; ++i) {
        const std::wstring section = MonitorSection(i);
        MonitorRule rule;
        rule.deviceId = ReadString(path, section.c_str(), L"DeviceId");
        rule.modelKey = ReadString(path, section.c_str(), L"Model");
        rule.name = ReadString(path, section.c_str(), L"Name");
        rule.mode = ClampMode(ReadInt(path, section.c_str(), L"Mode", 0), TaskbarMode::Visible);
        rule.lastHiddenMode =
            ClampMode(ReadInt(path, section.c_str(), L"LastHiddenMode", 2), TaskbarMode::Hidden);
        if (rule.lastHiddenMode == TaskbarMode::Visible) rule.lastHiddenMode = TaskbarMode::Hidden;
        if (!rule.deviceId.empty() || !rule.modelKey.empty()) rules.push_back(rule);
    }
}

void Config::Save() const {
    const std::wstring path = FilePath();
    EnsureUnicodeFile(path);

    WriteInt(path, kGeneral, L"PanicHotkeyVk", panicHotkey.vk);
    WriteInt(path, kGeneral, L"PanicHotkeyMods", panicHotkey.mods);
    WriteInt(path, kGeneral, L"ToggleHotkeyVk", toggleHotkey.vk);
    WriteInt(path, kGeneral, L"ToggleHotkeyMods", toggleHotkey.mods);
    WriteInt(path, kGeneral, L"StartWithWindows", startWithWindows ? 1 : 0);
    WriteInt(path, kGeneral, L"StartupMethod", static_cast<int>(startupMethod));
    WriteInt(path, kGeneral, L"TrayHintShown", trayHintShown ? 1 : 0);
    WriteInt(path, kGeneral, L"PrimaryWarningShown", primaryWarningShown ? 1 : 0);
    WriteInt(path, kGeneral, L"AutoUpdate", autoUpdate ? 1 : 0);

    // Drop stale monitor sections before writing the current list.
    const int oldCount = ReadInt(path, kMonitors, L"Count", 0);
    for (int i = 0; i < oldCount; ++i) {
        WritePrivateProfileStringW(MonitorSection(i).c_str(), nullptr, nullptr, path.c_str());
    }
    WriteInt(path, kMonitors, L"Count", static_cast<int>(rules.size()));
    for (size_t i = 0; i < rules.size(); ++i) {
        const std::wstring section = MonitorSection(i);
        WriteString(path, section.c_str(), L"Name", rules[i].name);
        WriteString(path, section.c_str(), L"DeviceId", rules[i].deviceId);
        WriteString(path, section.c_str(), L"Model", rules[i].modelKey);
        WriteInt(path, section.c_str(), L"Mode", static_cast<int>(rules[i].mode));
        WriteInt(path, section.c_str(), L"LastHiddenMode", static_cast<int>(rules[i].lastHiddenMode));
    }
}

int Config::ReadBootAttempts() { return ReadInt(FilePath(), kState, L"BootAttempts", 0); }

void Config::WriteBootAttempts(int count) {
    const std::wstring path = FilePath();
    EnsureUnicodeFile(path);
    WriteInt(path, kState, L"BootAttempts", count);
}

long long Config::ReadLastUpdateCheck() {
    const std::wstring text = ReadString(FilePath(), kState, L"LastUpdateCheck");
    return text.empty() ? 0 : _wtoi64(text.c_str());
}

void Config::WriteLastUpdateCheck(long long unixSeconds) {
    const std::wstring path = FilePath();
    EnsureUnicodeFile(path);
    WriteString(path, kState, L"LastUpdateCheck", std::to_wstring(unixSeconds));
}

std::wstring Config::ReadNotifiedVersion() { return ReadString(FilePath(), kState, L"NotifiedVersion"); }

void Config::WriteNotifiedVersion(const std::wstring& version) {
    const std::wstring path = FilePath();
    EnsureUnicodeFile(path);
    WriteString(path, kState, L"NotifiedVersion", version);
}
