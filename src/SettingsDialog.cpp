#include "SettingsDialog.h"

#include <commctrl.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <string>

#include "Application.h"
#include "resource.h"
#include "version.h"

namespace {

WORD ToHotkeyControl(const Hotkey& key) {
    BYTE flags = 0;
    if (key.mods & MOD_SHIFT) flags |= HOTKEYF_SHIFT;
    if (key.mods & MOD_CONTROL) flags |= HOTKEYF_CONTROL;
    if (key.mods & MOD_ALT) flags |= HOTKEYF_ALT;
    return MAKEWORD(static_cast<BYTE>(key.vk), flags);
}

Hotkey FromHotkeyControl(WORD value) {
    Hotkey key;
    key.vk = LOBYTE(value);
    const BYTE flags = HIBYTE(value);
    if (flags & HOTKEYF_SHIFT) key.mods |= MOD_SHIFT;
    if (flags & HOTKEYF_CONTROL) key.mods |= MOD_CONTROL;
    if (flags & HOTKEYF_ALT) key.mods |= MOD_ALT;
    return key;
}

const wchar_t* ModeHint(TaskbarMode mode, bool primary) {
    switch (mode) {
        case TaskbarMode::Visible:
            return L"Windows shows the taskbar on this monitor as usual.";
        case TaskbarMode::AutoHide:
            return primary ? L"Hidden until the mouse touches the screen edge. Maximized windows "
                             L"use the full screen. The tray icons appear with it."
                           : L"Hidden until the mouse touches the screen edge. Maximized windows "
                             L"use the full screen.";
        case TaskbarMode::Hidden:
            return primary ? L"Completely removed; windows use the full screen. This taskbar holds "
                             L"the tray icons, so use the pause shortcut to get it back."
                           : L"Completely removed; windows use the full screen.";
    }
    return L"";
}

}  // namespace

SettingsDialog::SettingsDialog(Application& app) : app_(app) {}

SettingsDialog::~SettingsDialog() { Destroy(); }

void SettingsDialog::Show() {
    if (!hwnd_) {
        hwnd_ = CreateDialogParamW(app_.Instance(), MAKEINTRESOURCEW(IDD_SETTINGS), nullptr,
                                   DialogProc, reinterpret_cast<LPARAM>(this));
        if (!hwnd_) return;
        CenterOnCursorMonitor();
    }
    Refresh();
    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
}

void SettingsDialog::Hide() {
    if (!hwnd_ || !IsWindowVisible(hwnd_)) return;
    ApplyHotkeysFromControls();
    ShowWindow(hwnd_, SW_HIDE);
    app_.OnSettingsHidden();
}

void SettingsDialog::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void SettingsDialog::Refresh() {
    if (!hwnd_) return;
    updating_ = true;
    FillMonitorList();
    UpdateModeControls();
    UpdateStartupControls();
    UpdateHotkeyControls();
    UpdateStatus();
    UpdateUpdateControls();
    updating_ = false;
}

bool SettingsDialog::CaptureHotkey(UINT mods, UINT vk) {
    if (!hwnd_ || GetForegroundWindow() != hwnd_) return false;
    HWND focus = GetFocus();
    if (focus != GetDlgItem(hwnd_, IDC_HOTKEY_PANIC) && focus != GetDlgItem(hwnd_, IDC_HOTKEY_TOGGLE)) {
        return false;
    }
    Hotkey key;
    key.vk = vk;
    key.mods = mods & (MOD_ALT | MOD_CONTROL | MOD_SHIFT);
    SendMessageW(focus, HKM_SETHOTKEY, ToHotkeyControl(key), 0);
    ApplyHotkeysFromControls();
    return true;
}

// ---------------------------------------------------------------------------

// Open where the user is looking: the monitor under the mouse.
void SettingsDialog::CenterOnCursorMonitor() {
    POINT pt{};
    GetCursorPos(&pt);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi)) return;
    // Moving first lets per-monitor DPI scaling resize the dialog for that screen.
    SetWindowPos(hwnd_, nullptr, mi.rcWork.left, mi.rcWork.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    RECT rc{};
    GetWindowRect(hwnd_, &rc);
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    const int x = mi.rcWork.left + std::max(0L, (mi.rcWork.right - mi.rcWork.left - w) / 2);
    const int y = mi.rcWork.top + std::max(0L, (mi.rcWork.bottom - mi.rcWork.top - h) / 2);
    SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void SettingsDialog::InitControls() {
    HICON big = static_cast<HICON>(LoadImageW(app_.Instance(), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                              GetSystemMetrics(SM_CXICON),
                                              GetSystemMetrics(SM_CYICON), 0));
    HICON small = static_cast<HICON>(LoadImageW(app_.Instance(), MAKEINTRESOURCEW(IDI_APP),
                                                IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                                GetSystemMetrics(SM_CYSMICON), 0));
    SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
    SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));

    HWND list = GetDlgItem(hwnd_, IDC_MONITOR_LIST);
    SetWindowTheme(list, L"Explorer", nullptr);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    RECT rc{};
    GetClientRect(list, &rc);
    // Leave room for a vertical scrollbar so a horizontal one never appears.
    const int width = rc.right - rc.left - GetSystemMetrics(SM_CXVSCROLL) - 4;
    struct Column {
        const wchar_t* title;
        int percent;
    };
    const Column columns[] = {{L"#", 8}, {L"Monitor", 42}, {L"Resolution", 25}, {L"Taskbar", 25}};
    for (int i = 0; i < 4; ++i) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        col.pszText = const_cast<wchar_t*>(columns[i].title);
        col.cx = width * columns[i].percent / 100;
        col.iSubItem = i;
        ListView_InsertColumn(list, i, &col);
    }

    SetDlgItemTextW(hwnd_, IDC_LINK,
                    L"<a href=\"https://github.com/MatanItzhaki12/M-TaskbarHider-WIN\">GitHub</a>"
                    L"  ·  v" APP_VERSION_STR);

    HWND combo = GetDlgItem(hwnd_, IDC_MODE_COMBO);
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Visible"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Auto-hide (show on mouse-over)"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Hidden"));

    // Shortcuts must include Ctrl or Alt so plain typing is never captured.
    for (int id : {IDC_HOTKEY_PANIC, IDC_HOTKEY_TOGGLE}) {
        SendDlgItemMessageW(hwnd_, id, HKM_SETRULES, HKCOMB_NONE | HKCOMB_S,
                            MAKELPARAM(HOTKEYF_CONTROL | HOTKEYF_ALT, 0));
    }
}

void SettingsDialog::FillMonitorList() {
    HWND list = GetDlgItem(hwnd_, IDC_MONITOR_LIST);
    int selected = SelectedMonitor();
    const auto& monitors = app_.Monitors();
    if (selected < 0 || selected >= static_cast<int>(monitors.size())) selected = 0;

    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (size_t i = 0; i < monitors.size(); ++i) {
        const MonitorInfo& m = monitors[i];
        std::wstring number = std::to_wstring(m.number);
        std::wstring name = m.friendlyName + (m.primary ? L"  (main)" : L"");
        std::wstring resolution = m.Resolution();
        std::wstring mode = ModeName(app_.ModeOf(i));

        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(i);
        item.pszText = number.data();
        ListView_InsertItem(list, &item);
        ListView_SetItemText(list, static_cast<int>(i), 1, name.data());
        ListView_SetItemText(list, static_cast<int>(i), 2, resolution.data());
        ListView_SetItemText(list, static_cast<int>(i), 3, mode.data());
    }
    if (!monitors.empty()) {
        ListView_SetItemState(list, selected, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
}

int SettingsDialog::SelectedMonitor() const {
    if (!hwnd_) return -1;
    return ListView_GetNextItem(GetDlgItem(hwnd_, IDC_MONITOR_LIST), -1, LVNI_SELECTED);
}

void SettingsDialog::UpdateModeControls() {
    const int index = SelectedMonitor();
    const bool valid = index >= 0 && index < static_cast<int>(app_.Monitors().size());
    EnableWindow(GetDlgItem(hwnd_, IDC_MODE_COMBO), valid);
    if (!valid) {
        SetDlgItemTextW(hwnd_, IDC_MODE_HINT, L"Select a monitor above.");
        return;
    }
    const TaskbarMode mode = app_.ModeOf(index);
    SendDlgItemMessageW(hwnd_, IDC_MODE_COMBO, CB_SETCURSEL, static_cast<WPARAM>(mode), 0);
    SetDlgItemTextW(hwnd_, IDC_MODE_HINT, ModeHint(mode, app_.Monitors()[index].primary));
}

void SettingsDialog::UpdateStartupControls() {
    const Config& cfg = app_.Settings();
    CheckDlgButton(hwnd_, IDC_AUTOSTART, cfg.startWithWindows ? BST_CHECKED : BST_UNCHECKED);
    CheckRadioButton(hwnd_, IDC_METHOD_RUNKEY, IDC_METHOD_TASK,
                     cfg.startupMethod == StartupMethod::ScheduledTask ? IDC_METHOD_TASK
                                                                       : IDC_METHOD_RUNKEY);
    EnableWindow(GetDlgItem(hwnd_, IDC_METHOD_RUNKEY), cfg.startWithWindows);
    EnableWindow(GetDlgItem(hwnd_, IDC_METHOD_TASK), cfg.startWithWindows);
}

void SettingsDialog::UpdateHotkeyControls() {
    const Config& cfg = app_.Settings();
    SendDlgItemMessageW(hwnd_, IDC_HOTKEY_PANIC, HKM_SETHOTKEY, ToHotkeyControl(cfg.panicHotkey), 0);
    SendDlgItemMessageW(hwnd_, IDC_HOTKEY_TOGGLE, HKM_SETHOTKEY, ToHotkeyControl(cfg.toggleHotkey), 0);
    const std::wstring problem = app_.HotkeyProblem();
    SetDlgItemTextW(hwnd_, IDC_HOTKEY_STATUS,
                    problem.empty() ? L"Click a box and press the new key combination." : problem.c_str());
}

void SettingsDialog::UpdateStatus() {
    std::wstring status;
    if (app_.IsPaused()) {
        status = app_.InSafeMode() ? L"⚠  Safe mode: paused after repeated startup problems."
                                   : L"⏸  Paused — every taskbar is visible.";
    } else {
        const int n = app_.SuppressedCount();
        status = L"✔  Active — ";
        status += n == 0 ? L"no taskbars hidden."
                         : std::to_wstring(n) + (n == 1 ? L" taskbar hidden." : L" taskbars hidden.");
    }
    SetDlgItemTextW(hwnd_, IDC_STATUS, status.c_str());
    SetDlgItemTextW(hwnd_, IDC_PAUSE, app_.IsPaused() ? L"&Resume" : L"&Pause");
}

void SettingsDialog::UpdateUpdateControls() {
    CheckDlgButton(hwnd_, IDC_AUTOUPDATE, app_.Settings().autoUpdate ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(hwnd_, IDC_UPDATE_CHECK), !app_.UpdateBusy());
    std::wstring status = app_.UpdateStatus();
    if (status.empty()) {
        status = L"Updates come from the project's GitHub releases and are checked once a day.";
    }
    SetDlgItemTextW(hwnd_, IDC_UPDATE_STATUS, status.c_str());
}

void SettingsDialog::ApplyHotkeysFromControls() {
    if (!hwnd_) return;
    const Hotkey panic = FromHotkeyControl(
        static_cast<WORD>(SendDlgItemMessageW(hwnd_, IDC_HOTKEY_PANIC, HKM_GETHOTKEY, 0, 0)));
    const Hotkey toggle = FromHotkeyControl(
        static_cast<WORD>(SendDlgItemMessageW(hwnd_, IDC_HOTKEY_TOGGLE, HKM_GETHOTKEY, 0, 0)));
    const Config& cfg = app_.Settings();
    if (panic == cfg.panicHotkey && toggle == cfg.toggleHotkey) return;
    app_.SetHotkeys(panic, toggle);
}

void SettingsDialog::OnStartupChanged() {
    const bool enabled = IsDlgButtonChecked(hwnd_, IDC_AUTOSTART) == BST_CHECKED;
    const StartupMethod method = IsDlgButtonChecked(hwnd_, IDC_METHOD_TASK) == BST_CHECKED
                                     ? StartupMethod::ScheduledTask
                                     : StartupMethod::RunKey;
    const Config& cfg = app_.Settings();
    if (enabled == cfg.startWithWindows && (!enabled || method == cfg.startupMethod)) return;
    app_.SetStartup(enabled, method, hwnd_);
    Refresh();  // reflects the real outcome (e.g. a declined UAC prompt)
}

// ---------------------------------------------------------------------------

INT_PTR CALLBACK SettingsDialog::DialogProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    SettingsDialog* self = nullptr;
    if (message == WM_INITDIALOG) {
        self = reinterpret_cast<SettingsDialog*>(lParam);
        SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, DWLP_USER));
    }
    return self ? self->HandleMessage(message, wParam, lParam) : FALSE;
}

INT_PTR SettingsDialog::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_INITDIALOG:
            InitControls();
            Refresh();
            return TRUE;

        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (updating_) return TRUE;
            switch (id) {
                case IDC_MODE_COMBO:
                    if (code == CBN_SELCHANGE) {
                        const int index = SelectedMonitor();
                        const int mode =
                            static_cast<int>(SendDlgItemMessageW(hwnd_, IDC_MODE_COMBO, CB_GETCURSEL, 0, 0));
                        if (index >= 0 && mode >= 0) {
                            app_.SetMode(index, static_cast<TaskbarMode>(mode), hwnd_);
                        }
                    }
                    return TRUE;
                case IDC_IDENTIFY:
                    app_.Identify();
                    return TRUE;
                case IDC_AUTOSTART:
                case IDC_METHOD_RUNKEY:
                case IDC_METHOD_TASK:
                    if (code == BN_CLICKED) OnStartupChanged();
                    return TRUE;
                case IDC_HOTKEY_PANIC:
                case IDC_HOTKEY_TOGGLE:
                    if (code == EN_CHANGE) ApplyHotkeysFromControls();
                    return TRUE;
                case IDC_PAUSE:
                    app_.SetPaused(!app_.IsPaused(), false);
                    return TRUE;
                case IDC_AUTOUPDATE:
                    if (code == BN_CLICKED) {
                        app_.SetAutoUpdate(IsDlgButtonChecked(hwnd_, IDC_AUTOUPDATE) == BST_CHECKED);
                    }
                    return TRUE;
                case IDC_UPDATE_CHECK:
                    app_.CheckForUpdates(true);
                    return TRUE;
                case IDOK:
                case IDCANCEL:
                    Hide();
                    return TRUE;
            }
            break;
        }

        case WM_NOTIFY: {
            const auto* header = reinterpret_cast<const NMHDR*>(lParam);
            if (header->idFrom == IDC_MONITOR_LIST && header->code == LVN_ITEMCHANGED) {
                const auto* change = reinterpret_cast<const NMLISTVIEW*>(lParam);
                if (!updating_ && (change->uChanged & LVIF_STATE) &&
                    (change->uNewState & LVIS_SELECTED)) {
                    updating_ = true;
                    UpdateModeControls();
                    updating_ = false;
                }
                return TRUE;
            }
            if (header->idFrom == IDC_LINK && (header->code == NM_CLICK || header->code == NM_RETURN)) {
                const auto* link = reinterpret_cast<const NMLINK*>(lParam);
                ShellExecuteW(hwnd_, L"open", link->item.szUrl, nullptr, nullptr, SW_SHOWNORMAL);
                return TRUE;
            }
            break;
        }

        case WM_SYSCOMMAND:
            // Minimizing sends the window to the notification area.
            if ((wParam & 0xFFF0) == SC_MINIMIZE) {
                Hide();
                SetWindowLongPtrW(hwnd_, DWLP_MSGRESULT, 0);
                return TRUE;
            }
            break;

        case WM_CLOSE:
            Hide();
            return TRUE;
    }
    return FALSE;
}
