#include "TrayIcon.h"

#include <shellapi.h>

#include <cwchar>

namespace {
constexpr UINT kIconId = 1;

template <size_t N>
void CopyText(wchar_t (&dest)[N], const std::wstring& text) {
    wcsncpy(dest, text.c_str(), N - 1);
    dest[N - 1] = L'\0';
}
}  // namespace

TrayIcon::~TrayIcon() { Remove(); }

void TrayIcon::Create(HWND owner, UINT callbackMessage, HICON icon, const std::wstring& tooltip) {
    owner_ = owner;
    callback_ = callbackMessage;
    icon_ = icon;
    tooltip_ = tooltip;
    Add();
}

bool TrayIcon::Add() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_;
    nid.uID = kIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = callback_;
    nid.hIcon = icon_;
    CopyText(nid.szTip, tooltip_);
    added_ = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    if (added_) {
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
    return added_;
}

void TrayIcon::Recreate() {
    if (!owner_) return;
    Remove();
    Add();
}

void TrayIcon::Update(HICON icon, const std::wstring& tooltip) {
    icon_ = icon;
    tooltip_ = tooltip;
    if (!added_) {
        Add();
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_;
    nid.uID = kIconId;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.hIcon = icon_;
    CopyText(nid.szTip, tooltip_);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void TrayIcon::ShowBalloon(const std::wstring& title, const std::wstring& text) {
    if (!added_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_;
    nid.uID = kIconId;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO;
    CopyText(nid.szInfoTitle, title);
    CopyText(nid.szInfo, text);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void TrayIcon::Remove() {
    if (!added_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner_;
    nid.uID = kIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    added_ = false;
}
