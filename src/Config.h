// M-TaskbarHider - per-monitor taskbar control for Windows.
// Persistent user settings (stored as a UTF-16 INI file in %APPDATA%).
#pragma once

#include <windows.h>

#include <string>
#include <vector>

// What the taskbar on a given monitor should do.
enum class TaskbarMode : int {
    Visible = 0,   // untouched - Windows manages it as usual
    AutoHide = 1,  // hidden, slides in when the mouse touches the screen edge
    Hidden = 2,    // completely removed
};

const wchar_t* ModeName(TaskbarMode mode);

enum class StartupMethod : int {
    RunKey = 0,         // HKCU\...\Run (standard "startup app")
    ScheduledTask = 1,  // Task Scheduler logon trigger (no startup delay)
};

// A global hotkey. `mods` uses the MOD_* flags of RegisterHotKey.
struct Hotkey {
    UINT vk = 0;
    UINT mods = 0;

    bool IsSet() const { return vk != 0; }
    bool operator==(const Hotkey& o) const { return vk == o.vk && mods == o.mods; }
    std::wstring ToString() const;  // e.g. "Ctrl+Alt+Shift+R"
};

// The user's choice for one physical monitor.
struct MonitorRule {
    std::wstring deviceId;  // monitor device path (unique per monitor + port)
    std::wstring modelKey;  // EDID manufacturer:product (survives port changes)
    std::wstring name;      // last seen friendly name, for humans reading the INI
    TaskbarMode mode = TaskbarMode::Visible;
    TaskbarMode lastHiddenMode = TaskbarMode::Hidden;  // restored by the toggle hotkey
};

struct Config {
    std::vector<MonitorRule> rules;
    Hotkey panicHotkey{'R', MOD_CONTROL | MOD_ALT | MOD_SHIFT};
    Hotkey toggleHotkey{'T', MOD_CONTROL | MOD_ALT | MOD_SHIFT};
    bool startWithWindows = false;
    StartupMethod startupMethod = StartupMethod::RunKey;
    bool trayHintShown = false;
    bool primaryWarningShown = false;
    bool autoUpdate = true;  // check GitHub daily and install new releases

    void Load();
    void Save() const;

    // Consecutive starts that did not reach the "running fine" mark (safe mode).
    static int ReadBootAttempts();
    static void WriteBootAttempts(int count);

    // Bookkeeping for the updater, kept out of Save() so it never races the UI.
    static long long ReadLastUpdateCheck();  // Unix time in seconds, 0 = never
    static void WriteLastUpdateCheck(long long unixSeconds);
    static std::wstring ReadNotifiedVersion();  // last version we told the user about
    static void WriteNotifiedVersion(const std::wstring& version);

    static std::wstring Directory();
    static std::wstring FilePath();
};
