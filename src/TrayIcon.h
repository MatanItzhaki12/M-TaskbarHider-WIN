// Notification-area ("system tray") icon.
#pragma once

#include <windows.h>

#include <string>

class TrayIcon {
public:
    ~TrayIcon();

    void Create(HWND owner, UINT callbackMessage, HICON icon, const std::wstring& tooltip);
    void Update(HICON icon, const std::wstring& tooltip);
    void ShowBalloon(const std::wstring& title, const std::wstring& text);
    void Remove();

    // Call after Explorer restarts (TaskbarCreated) or when an earlier Create failed.
    void Recreate();
    bool IsAdded() const { return added_; }

private:
    bool Add();

    HWND owner_ = nullptr;
    UINT callback_ = 0;
    HICON icon_ = nullptr;
    std::wstring tooltip_;
    bool added_ = false;
};
