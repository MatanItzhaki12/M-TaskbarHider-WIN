// The application hub: owns the hidden main window, the engine, the tray icon
// and the settings window, and routes commands between them.
#pragma once

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "Config.h"
#include "Monitors.h"
#include "TaskbarEngine.h"
#include "TrayIcon.h"

class SettingsDialog;
struct UpdateJob;

namespace AppMsg {
constexpr UINT Tray = WM_APP + 1;
constexpr UINT ShowSettings = WM_APP + 2;  // sent by a second instance
constexpr UINT Enforce = WM_APP + 3;       // posted by the engine's WinEvent hook
constexpr UINT Pause = WM_APP + 4;         // sent by "M-TaskbarHider.exe --restore"
constexpr UINT Exit = WM_APP + 5;          // sent by "--exit" (installer / uninstaller)
constexpr UINT SetStartup = WM_APP + 6;    // sent by "--startup <mode>"
constexpr UINT UpdateDone = WM_APP + 7;    // posted by the update worker thread
}  // namespace AppMsg

constexpr wchar_t kMainWindowClass[] = L"MTaskbarHider.Main";

class Application {
public:
    explicit Application(HINSTANCE instance);
    ~Application();

    int Run(bool startInTray);

    // State for the UI.
    HINSTANCE Instance() const { return instance_; }
    const std::vector<MonitorInfo>& Monitors() const { return monitors_; }
    TaskbarMode ModeOf(size_t monitorIndex) const;
    bool IsPaused() const { return engine_.IsPaused(); }
    bool InSafeMode() const { return safeMode_; }
    int SuppressedCount() const { return engine_.SuppressedCount(); }
    const Config& Settings() const { return config_; }
    std::wstring HotkeyProblem() const { return hotkeyProblem_; }
    const std::wstring& UpdateStatus() const { return updateStatus_; }
    bool UpdateBusy() const { return updateBusy_; }

    // Commands from the UI and the tray.
    void SetMode(size_t monitorIndex, TaskbarMode mode, HWND owner);
    void SetPaused(bool paused, bool announce);
    bool SetStartup(bool enabled, StartupMethod method, HWND owner);
    void SetHotkeys(const Hotkey& panic, const Hotkey& toggle);
    void SetAutoUpdate(bool enabled);
    void CheckForUpdates(bool manual);
    void ShowSettings();
    void OnSettingsHidden();
    void Identify();
    void Exit();

private:
    static LRESULT CALLBACK WindowProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    bool CreateMainWindow();
    void RefreshMonitors();
    void PushTargets();
    void Enforce();
    void UpdateTimers();
    void StartFastEnforce(UINT durationMs);
    void RegisterHotkeys();
    void UnregisterHotkeys();
    void OnHotkey(int id, UINT mods, UINT vk);
    void ToggleMonitorUnderCursor();
    void UpdateTray();
    void ShowTrayMenu(POINT anchor);
    void NotifyUi();
    void ReconcileStartup();
    void OnUpdateDone(UpdateJob* job);
    void TryInstallPendingUpdate(bool manual);

    HINSTANCE instance_;
    HWND hwnd_ = nullptr;
    UINT taskbarCreatedMsg_ = 0;
    Config config_;
    std::vector<MonitorInfo> monitors_;
    std::vector<int> ruleOf_;  // monitor index -> index into config_.rules (or -1)
    TaskbarEngine engine_;
    TrayIcon tray_;
    std::unique_ptr<SettingsDialog> settings_;
    HICON iconActive_ = nullptr;
    HICON iconPaused_ = nullptr;
    std::wstring hotkeyProblem_;
    bool safeMode_ = false;
    bool enforcePending_ = false;
    bool autoHideTimerOn_ = false;
    DWORD fastEnforceUntil_ = 0;
    bool updateBusy_ = false;
    std::wstring updateStatus_;
    std::wstring pendingInstaller_;  // downloaded and verified, waiting to run
    std::wstring pendingVersion_;
};
