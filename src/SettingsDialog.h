// The settings window (a modeless dialog defined in res/app.rc).
#pragma once

#include <windows.h>

class Application;

class SettingsDialog {
public:
    explicit SettingsDialog(Application& app);
    ~SettingsDialog();

    void Show();
    void Hide();
    void Destroy();
    void Refresh();  // re-read everything from the application
    HWND Handle() const { return hwnd_; }

    // If a shortcut box has keyboard focus, store this key combination in it
    // and return true (used for combinations that are already registered).
    bool CaptureHotkey(UINT mods, UINT vk);

private:
    static INT_PTR CALLBACK DialogProc(HWND, UINT, WPARAM, LPARAM);
    INT_PTR HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    void InitControls();
    void CenterOnCursorMonitor();
    void FillMonitorList();
    void UpdateModeControls();
    void UpdateStartupControls();
    void UpdateHotkeyControls();
    void UpdateStatus();
    void UpdateUpdateControls();
    void ApplyHotkeysFromControls();
    void OnStartupChanged();
    int SelectedMonitor() const;

    Application& app_;
    HWND hwnd_ = nullptr;
    bool updating_ = false;  // suppress change notifications while we fill controls
};
