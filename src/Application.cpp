#include "Application.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <ctime>

#include "IdentifyOverlay.h"
#include "SettingsDialog.h"
#include "Startup.h"
#include "Updater.h"
#include "Watchdog.h"
#include "resource.h"

namespace {

enum TimerId : UINT_PTR {
    kTimerEnforce = 1,    // periodic safety net
    kTimerAutoHide = 2,   // cursor polling for auto-hide monitors
    kTimerBootOk = 3,     // marks this start as successful (safe mode counter)
    kTimerDisplay = 4,    // debounce for display changes
    kTimerWorkArea = 5,   // debounce for work-area changes made by others
    kTimerUpdate = 6,     // update checks: once shortly after start, then hourly
};

constexpr UINT kEnforceSlowMs = 2000;
constexpr UINT kEnforceFastMs = 250;
constexpr UINT kAutoHidePollMs = 50;
constexpr UINT kBootOkMs = 30000;
constexpr int kSafeModeThreshold = 3;
constexpr UINT kFirstUpdateCheckMs = 60 * 1000;
constexpr UINT kUpdateTimerMs = 60 * 60 * 1000;
constexpr long long kUpdateIntervalSeconds = 24 * 60 * 60;

enum HotkeyId : int { kHotkeyPanic = 1, kHotkeyToggle = 2 };

enum MenuId : UINT {
    kMenuOpen = 100,
    kMenuPause = 101,
    kMenuIdentify = 102,
    kMenuExit = 103,
    kMenuUpdate = 104,
    kMenuMonitorBase = 1000,  // + monitorIndex * 3 + mode
};

// Fullscreen games, videos and presentations: never interrupt them with an update.
bool UserIsBusy() {
    QUERY_USER_NOTIFICATION_STATE state{};
    if (FAILED(SHQueryUserNotificationState(&state))) return false;
    return state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN ||
           state == QUNS_PRESENTATION_MODE;
}

long long Now() { return static_cast<long long>(std::time(nullptr)); }

}  // namespace

// Work handed to the update thread and posted back with the result.
struct UpdateJob {
    HWND hwnd = nullptr;
    bool manual = false;
    bool download = false;  // fetch and verify the installer if there is a newer version
    bool ok = false;
    bool newer = false;
    Updater::Release release;
    std::wstring installer;  // set when downloaded and verified
    std::wstring error;
};

static DWORD WINAPI UpdateThread(void* param) {
    auto* job = static_cast<UpdateJob*>(param);
    job->ok = Updater::FetchLatest(&job->release, &job->error);
    if (job->ok) {
        job->newer = Updater::CompareVersions(job->release.version, Updater::CurrentVersion()) > 0;
        if (job->newer && job->download &&
            !Updater::DownloadVerifiedInstaller(job->release, &job->installer, &job->error)) {
            job->installer.clear();
        }
    }
    if (!PostMessageW(job->hwnd, AppMsg::UpdateDone, 0, reinterpret_cast<LPARAM>(job))) delete job;
    return 0;
}

Application::Application(HINSTANCE instance) : instance_(instance) {}

Application::~Application() = default;

// ---------------------------------------------------------------------------
// Startup
// ---------------------------------------------------------------------------

int Application::Run(bool startInTray) {
    config_.Load();

    // Safe mode: if the last few starts never reached the "running fine" mark,
    // something about the current setup is crashing us. Start paused.
    const int attempts = Config::ReadBootAttempts();
    safeMode_ = attempts >= kSafeModeThreshold;
    Config::WriteBootAttempts(attempts + 1);

    if (!CreateMainWindow()) return 1;
    Watchdog::Launch();

    iconActive_ = nullptr;
    iconPaused_ = nullptr;
    LoadIconMetric(instance_, MAKEINTRESOURCEW(IDI_TRAY_ACTIVE), LIM_SMALL, &iconActive_);
    LoadIconMetric(instance_, MAKEINTRESOURCEW(IDI_TRAY_PAUSED), LIM_SMALL, &iconPaused_);

    engine_.Initialize(hwnd_, AppMsg::Enforce);
    if (safeMode_) engine_.SetPaused(true);
    RefreshMonitors();

    tray_.Create(hwnd_, AppMsg::Tray, safeMode_ ? iconPaused_ : iconActive_, L"M-TaskbarHider");
    UpdateTray();
    RegisterHotkeys();

    // Keep the startup path current if the executable moved.
    if (config_.startWithWindows && config_.startupMethod == StartupMethod::RunKey &&
        !Startup::RunKeyMatches(Startup::CurrentExePath()) &&
        !Startup::IsOnUnreliableDrive(Startup::CurrentExePath())) {
        Startup::SetRunKey(true, Startup::CurrentExePath());
    }

    StartFastEnforce(20000);  // Explorer may still be building its taskbars right after sign-in
    SetTimer(hwnd_, kTimerBootOk, kBootOkMs, nullptr);
    SetTimer(hwnd_, kTimerUpdate, kFirstUpdateCheckMs, nullptr);

    settings_ = std::make_unique<SettingsDialog>(*this);
    if (!startInTray || safeMode_) ShowSettings();
    if (safeMode_) {
        tray_.ShowBalloon(L"M-TaskbarHider started in safe mode",
                          L"It did not start correctly several times in a row, so every taskbar "
                          L"was left visible. Press Resume in the settings window when ready.");
    }

    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        HWND dialog = settings_ ? settings_->Handle() : nullptr;
        if (dialog && IsDialogMessageW(dialog, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

bool Application::CreateMainWindow() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance_;
    wc.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP));
    wc.lpszClassName = kMainWindowClass;
    if (!RegisterClassExW(&wc)) return false;

    // A real (hidden) top-level window: message-only windows do not receive
    // the broadcasts we depend on (TaskbarCreated, WM_DISPLAYCHANGE, ...).
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kMainWindowClass, L"M-TaskbarHider", WS_POPUP, 0, 0,
                            0, 0, nullptr, nullptr, instance_, this);
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    // Let the (non-elevated) shell reach us even if we were started elevated.
    ChangeWindowMessageFilterEx(hwnd_, taskbarCreatedMsg_, MSGFLT_ALLOW, nullptr);
    return hwnd_ != nullptr;
}

// ---------------------------------------------------------------------------
// Monitors and rules
// ---------------------------------------------------------------------------

void Application::RefreshMonitors() {
    monitors_ = EnumerateMonitors();
    ruleOf_.assign(monitors_.size(), -1);
    std::vector<bool> used(config_.rules.size(), false);
    bool changed = false;

    // 1) Exact hardware path: same monitor on the same connector.
    for (size_t m = 0; m < monitors_.size(); ++m) {
        for (size_t r = 0; r < config_.rules.size(); ++r) {
            if (!used[r] && config_.rules[r].deviceId == monitors_[m].deviceId) {
                ruleOf_[m] = static_cast<int>(r);
                used[r] = true;
                break;
            }
        }
    }

    // 2) Same monitor model moved to another connector: match it when the
    //    model is unambiguous (exactly one such monitor and one such rule).
    for (size_t m = 0; m < monitors_.size(); ++m) {
        if (ruleOf_[m] != -1 || monitors_[m].modelKey.empty()) continue;
        int sameModelMonitors = 0;
        for (const auto& other : monitors_) {
            if (other.modelKey == monitors_[m].modelKey) ++sameModelMonitors;
        }
        if (sameModelMonitors != 1) continue;
        int candidate = -1, candidates = 0;
        for (size_t r = 0; r < config_.rules.size(); ++r) {
            if (!used[r] && config_.rules[r].modelKey == monitors_[m].modelKey) {
                candidate = static_cast<int>(r);
                ++candidates;
            }
        }
        if (candidates == 1) {
            ruleOf_[m] = candidate;
            used[candidate] = true;
            config_.rules[candidate].deviceId = monitors_[m].deviceId;
            changed = true;
        }
    }

    for (size_t m = 0; m < monitors_.size(); ++m) {
        if (ruleOf_[m] >= 0 && config_.rules[ruleOf_[m]].name != monitors_[m].friendlyName) {
            config_.rules[ruleOf_[m]].name = monitors_[m].friendlyName;
            changed = true;
        }
    }
    if (changed) config_.Save();

    PushTargets();
    Enforce();
    NotifyUi();
}

TaskbarMode Application::ModeOf(size_t monitorIndex) const {
    if (monitorIndex >= ruleOf_.size() || ruleOf_[monitorIndex] < 0) return TaskbarMode::Visible;
    return config_.rules[ruleOf_[monitorIndex]].mode;
}

void Application::PushTargets() {
    std::vector<MonitorTarget> targets;
    for (size_t i = 0; i < monitors_.size(); ++i) {
        targets.push_back({monitors_[i].handle, ModeOf(i)});
    }
    engine_.SetTargets(std::move(targets));
}

void Application::SetMode(size_t monitorIndex, TaskbarMode mode, HWND owner) {
    if (monitorIndex >= monitors_.size()) return;
    const MonitorInfo& monitor = monitors_[monitorIndex];

    if (monitor.primary && mode == TaskbarMode::Hidden && !config_.primaryWarningShown) {
        const std::wstring text =
            L"Monitor " + std::to_wstring(monitor.number) +
            L" is your main display. Its taskbar also holds the notification area, which includes "
            L"the M-TaskbarHider icon.\n\nWhile it is hidden you can still:\n"
            L"  •  press " + config_.panicHotkey.ToString() + L" to show every taskbar again\n"
            L"  •  start M-TaskbarHider again to open this window\n\nHide it anyway?";
        if (MessageBoxW(owner, text.c_str(), L"M-TaskbarHider",
                        MB_YESNO | MB_ICONINFORMATION | MB_DEFBUTTON1) != IDYES) {
            NotifyUi();
            return;
        }
        config_.primaryWarningShown = true;
    }

    int r = ruleOf_[monitorIndex];
    if (r < 0) {
        MonitorRule rule;
        rule.deviceId = monitor.deviceId;
        rule.modelKey = monitor.modelKey;
        rule.name = monitor.friendlyName;
        config_.rules.push_back(rule);
        r = static_cast<int>(config_.rules.size()) - 1;
        ruleOf_[monitorIndex] = r;
    }
    config_.rules[r].mode = mode;
    if (mode != TaskbarMode::Visible) config_.rules[r].lastHiddenMode = mode;
    config_.Save();

    PushTargets();
    Enforce();
    NotifyUi();
}

void Application::ToggleMonitorUnderCursor() {
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR target = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    for (size_t i = 0; i < monitors_.size(); ++i) {
        if (monitors_[i].handle != target) continue;
        const TaskbarMode current = ModeOf(i);
        TaskbarMode next = TaskbarMode::Visible;
        if (current == TaskbarMode::Visible) {
            next = ruleOf_[i] >= 0 ? config_.rules[ruleOf_[i]].lastHiddenMode : TaskbarMode::Hidden;
        }
        // Skip the one-time primary-monitor warning: the user pressed a hotkey on purpose.
        const bool warned = config_.primaryWarningShown;
        config_.primaryWarningShown = true;
        SetMode(i, next, nullptr);
        config_.primaryWarningShown = warned;
        config_.Save();
        if (IsPaused()) {
            tray_.ShowBalloon(L"M-TaskbarHider is paused",
                              L"The change was saved and will apply when you resume.");
        }
        return;
    }
}

// ---------------------------------------------------------------------------
// Engine driving
// ---------------------------------------------------------------------------

void Application::Enforce() {
    enforcePending_ = false;
    engine_.Enforce();
    UpdateTimers();
    UpdateTray();
    if (engine_.ConsumeConflictNotice()) {
        tray_.ShowBalloon(L"Windows keeps restoring a taskbar",
                          L"To avoid flicker, M-TaskbarHider left it visible and will try again "
                          L"in a minute.");
        NotifyUi();
    }
}

void Application::UpdateTimers() {
    const bool wantAutoHide = engine_.WantsAutoHideTimer();
    if (wantAutoHide != autoHideTimerOn_) {
        if (wantAutoHide) {
            SetTimer(hwnd_, kTimerAutoHide, kAutoHidePollMs, nullptr);
        } else {
            KillTimer(hwnd_, kTimerAutoHide);
        }
        autoHideTimerOn_ = wantAutoHide;
    }
}

void Application::StartFastEnforce(UINT durationMs) {
    fastEnforceUntil_ = GetTickCount() + durationMs;
    SetTimer(hwnd_, kTimerEnforce, kEnforceFastMs, nullptr);
}

void Application::SetPaused(bool paused, bool announce) {
    if (!paused) safeMode_ = false;
    engine_.SetPaused(paused);
    UpdateTimers();
    UpdateTray();
    NotifyUi();
    if (announce) {
        if (paused) {
            tray_.ShowBalloon(L"All taskbars restored",
                              L"M-TaskbarHider is paused. Press " + config_.panicHotkey.ToString() +
                                  L" again or use the tray menu to resume.");
        } else {
            tray_.ShowBalloon(L"M-TaskbarHider resumed", L"Your taskbar rules are active again.");
        }
    }
}

// ---------------------------------------------------------------------------
// Hotkeys
// ---------------------------------------------------------------------------

void Application::RegisterHotkeys() {
    UnregisterHotkeys();
    hotkeyProblem_.clear();
    auto reg = [&](int id, const Hotkey& key, const wchar_t* what) {
        if (!key.IsSet()) return;
        if (!RegisterHotKey(hwnd_, id, key.mods | MOD_NOREPEAT, key.vk)) {
            if (!hotkeyProblem_.empty()) hotkeyProblem_ += L" ";
            hotkeyProblem_ += key.ToString() + L" (" + what + L") is already used by another program.";
        }
    };
    reg(kHotkeyPanic, config_.panicHotkey, L"pause");
    if (config_.toggleHotkey == config_.panicHotkey && config_.toggleHotkey.IsSet()) {
        hotkeyProblem_ += L" Both shortcuts are the same.";
    } else {
        reg(kHotkeyToggle, config_.toggleHotkey, L"toggle");
    }
}

void Application::UnregisterHotkeys() {
    UnregisterHotKey(hwnd_, kHotkeyPanic);
    UnregisterHotKey(hwnd_, kHotkeyToggle);
}

void Application::SetHotkeys(const Hotkey& panic, const Hotkey& toggle) {
    config_.panicHotkey = panic;
    config_.toggleHotkey = toggle;
    config_.Save();
    RegisterHotkeys();
    NotifyUi();
}

void Application::OnHotkey(int id, UINT mods, UINT vk) {
    // While the user is recording a shortcut in the settings window, a
    // registered hotkey would swallow the keystroke - forward it instead.
    if (settings_ && settings_->CaptureHotkey(mods, vk)) return;

    if (id == kHotkeyPanic) {
        SetPaused(!IsPaused(), true);
    } else if (id == kHotkeyToggle) {
        ToggleMonitorUnderCursor();
    }
}

// ---------------------------------------------------------------------------
// Startup registration
// ---------------------------------------------------------------------------

bool Application::SetStartup(bool enabled, StartupMethod method, HWND owner) {
    std::wstring exe = Startup::CurrentExePath();

    // owner == HWND_MESSAGE means "requested from the command line": no prompts.
    if (enabled && owner != HWND_MESSAGE && Startup::IsOnUnreliableDrive(exe)) {
        const std::wstring text =
            L"M-TaskbarHider is running from a network or removable drive:\n" + exe +
            L"\n\nThat drive may not be available yet when Windows starts. Copy M-TaskbarHider to "
            L"this PC and start it from there?\n\n" + Startup::LocalInstallPath();
        const int answer =
            MessageBoxW(owner, text.c_str(), L"M-TaskbarHider", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (answer == IDCANCEL) return false;
        if (answer == IDYES) {
            std::wstring installed;
            if (!Startup::CopyToLocalInstall(&installed)) {
                MessageBoxW(owner, L"Copying failed. The startup entry was not changed.",
                            L"M-TaskbarHider", MB_OK | MB_ICONERROR);
                return false;
            }
            exe = installed;
        }
    }

    const bool ok = Startup::Apply(enabled, method, exe);

    if (!ok) {
        if (owner != HWND_MESSAGE) {
            MessageBoxW(owner,
                        method == StartupMethod::ScheduledTask
                            ? L"Windows did not allow the startup task to be changed (the "
                              L"administrator prompt was declined or blocked)."
                            : L"The startup entry could not be changed.",
                        L"M-TaskbarHider", MB_OK | MB_ICONWARNING);
        }
        ReconcileStartup();  // show whatever is really registered now
        NotifyUi();
        return false;
    }

    config_.startWithWindows = enabled;
    config_.startupMethod = method;
    config_.Save();
    NotifyUi();
    return true;
}

// The settings file can disagree with Windows (an older version, the
// installer, or someone editing Task Scheduler). Windows is the truth.
void Application::ReconcileStartup() {
    const Startup::State state = Startup::Detect();
    if (state.enabled == config_.startWithWindows &&
        (!state.enabled || state.method == config_.startupMethod)) {
        return;
    }
    config_.startWithWindows = state.enabled;
    if (state.enabled) config_.startupMethod = state.method;
    config_.Save();
    NotifyUi();
}

// ---------------------------------------------------------------------------
// Updates
// ---------------------------------------------------------------------------

void Application::SetAutoUpdate(bool enabled) {
    config_.autoUpdate = enabled;
    config_.Save();
    if (enabled && Now() - Config::ReadLastUpdateCheck() >= kUpdateIntervalSeconds) {
        CheckForUpdates(false);
    }
    NotifyUi();
}

void Application::CheckForUpdates(bool manual) {
    if (updateBusy_) return;
    if (!pendingInstaller_.empty()) {  // already downloaded
        TryInstallPendingUpdate(manual);
        return;
    }
    const Updater::Installation installation = Updater::DetectInstallation();
    auto* job = new UpdateJob;
    job->hwnd = hwnd_;
    job->manual = manual;
    // Automatic updates only for per-user installs: an all-users install would
    // need an administrator prompt out of nowhere. Portable copies only notify.
    job->download = installation.installed && (manual || installation.perUser);

    HANDLE thread = CreateThread(nullptr, 0, UpdateThread, job, 0, nullptr);
    if (!thread) {
        delete job;
        return;
    }
    CloseHandle(thread);
    updateBusy_ = true;
    updateStatus_ = L"Checking for updates...";
    NotifyUi();
}

void Application::OnUpdateDone(UpdateJob* job) {
    std::unique_ptr<UpdateJob> owned(job);
    updateBusy_ = false;

    if (!job->ok) {
        updateStatus_ = L"Could not check for updates. " + job->error;
        NotifyUi();
        return;
    }
    Config::WriteLastUpdateCheck(Now());
    const std::wstring& version = job->release.version;

    if (!job->newer) {
        updateStatus_ = L"You have the latest version (" + Updater::CurrentVersion() + L").";
        NotifyUi();
        return;
    }

    if (!job->installer.empty()) {
        pendingInstaller_ = job->installer;
        pendingVersion_ = version;
        TryInstallPendingUpdate(job->manual);
        return;
    }

    if (job->download) {  // a newer version exists but the download failed
        updateStatus_ = L"Version " + version + L" is available, but the download failed. " + job->error;
        NotifyUi();
        return;
    }

    // Portable copy (or an all-users install checked automatically): tell the
    // user once per version and let them decide.
    updateStatus_ = L"Version " + version + L" is available.";
    NotifyUi();
    if (job->manual) {
        const bool installed = Updater::DetectInstallation().installed;
        const std::wstring text =
            L"M-TaskbarHider " + version + L" is available (you have " + Updater::CurrentVersion() +
            L").\n\n" +
            (installed ? L"Open the download page?"
                       : L"This copy was not installed with the setup program, so it cannot update "
                         L"itself. Open the download page?");
        HWND owner = settings_ && IsWindowVisible(settings_->Handle()) ? settings_->Handle() : nullptr;
        if (MessageBoxW(owner, text.c_str(), L"M-TaskbarHider", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
            ShellExecuteW(nullptr, L"open", job->release.pageUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    } else if (Config::ReadNotifiedVersion() != version) {
        Config::WriteNotifiedVersion(version);
        tray_.ShowBalloon(L"M-TaskbarHider " + version + L" is available",
                          L"Open the settings and press \"Check now\" to get it.");
    }
}

void Application::TryInstallPendingUpdate(bool manual) {
    if (pendingInstaller_.empty()) return;
    if (GetFileAttributesW(pendingInstaller_.c_str()) == INVALID_FILE_ATTRIBUTES) {
        pendingInstaller_.clear();  // the temp folder was cleaned: download again next time
        return;
    }
    if (!manual && UserIsBusy()) {
        updateStatus_ = L"Version " + pendingVersion_ +
                        L" is ready and will install when no fullscreen app is running.";
        NotifyUi();
        return;
    }
    updateStatus_ = L"Installing version " + pendingVersion_ + L"...";
    NotifyUi();
    tray_.ShowBalloon(L"Updating M-TaskbarHider to " + pendingVersion_,
                      L"It will start again by itself in a few seconds.");
    // The installer closes this instance (--exit), replaces the files and
    // starts the new version.
    if (!Updater::LaunchInstaller(pendingInstaller_, Updater::DetectInstallation())) {
        updateStatus_ = L"The update to " + pendingVersion_ + L" could not be started.";
        NotifyUi();
    }
}

// ---------------------------------------------------------------------------
// UI
// ---------------------------------------------------------------------------

void Application::ShowSettings() {
    ReconcileStartup();
    if (settings_) settings_->Show();
}

void Application::OnSettingsHidden() {
    if (!config_.trayHintShown) {
        config_.trayHintShown = true;
        config_.Save();
        tray_.ShowBalloon(L"M-TaskbarHider is still running",
                          L"It keeps your taskbar rules active from the notification area. "
                          L"Click its icon to open the settings again.");
    }
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

void Application::Identify() { IdentifyOverlay::Show(instance_, monitors_); }

void Application::NotifyUi() {
    if (settings_) settings_->Refresh();
}

void Application::UpdateTray() {
    std::wstring tip = L"M-TaskbarHider\n";
    if (IsPaused()) {
        tip += safeMode_ ? L"Safe mode — paused" : L"Paused — all taskbars visible";
    } else {
        const int n = engine_.SuppressedCount();
        tip += n == 0 ? L"Active — no taskbars hidden"
                      : L"Active — " + std::to_wstring(n) + (n == 1 ? L" taskbar hidden"
                                                                         : L" taskbars hidden");
    }
    tray_.Update(IsPaused() ? iconPaused_ : iconActive_, tip);
}

void Application::ShowTrayMenu(POINT anchor) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kMenuOpen, L"&Open settings");
    SetMenuDefaultItem(menu, kMenuOpen, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    for (size_t i = 0; i < monitors_.size(); ++i) {
        HMENU sub = CreatePopupMenu();
        const UINT base = kMenuMonitorBase + static_cast<UINT>(i) * 3;
        for (int m = 0; m < 3; ++m) {
            AppendMenuW(sub, MF_STRING, base + m, ModeName(static_cast<TaskbarMode>(m)));
        }
        CheckMenuRadioItem(sub, base, base + 2, base + static_cast<UINT>(ModeOf(i)), MF_BYCOMMAND);
        std::wstring label = L"Monitor " + monitors_[i].Label();
        if (monitors_[i].primary) label += L" (main)";
        label += L"\t";
        label += ModeName(ModeOf(i));
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), label.c_str());
    }

    AppendMenuW(menu, MF_STRING, kMenuIdentify, L"&Identify monitors");
    AppendMenuW(menu, MF_STRING | (updateBusy_ ? MF_GRAYED : 0), kMenuUpdate, L"Check for &updates");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    std::wstring pause = IsPaused() ? L"&Resume" : L"&Pause (show all taskbars)";
    if (config_.panicHotkey.IsSet()) pause += L"\t" + config_.panicHotkey.ToString();
    AppendMenuW(menu, MF_STRING, kMenuPause, pause.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"E&xit");

    // Required so the menu closes when the user clicks elsewhere.
    SetForegroundWindow(hwnd_);
    const UINT flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON |
                       (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN);
    const UINT cmd = TrackPopupMenuEx(menu, flags, anchor.x, anchor.y, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd == kMenuOpen) {
        ShowSettings();
    } else if (cmd == kMenuPause) {
        SetPaused(!IsPaused(), false);
    } else if (cmd == kMenuIdentify) {
        Identify();
    } else if (cmd == kMenuUpdate) {
        ShowSettings();  // the result appears in the Updates section
        CheckForUpdates(true);
    } else if (cmd == kMenuExit) {
        Exit();
    } else if (cmd >= kMenuMonitorBase) {
        const size_t index = (cmd - kMenuMonitorBase) / 3;
        const auto mode = static_cast<TaskbarMode>((cmd - kMenuMonitorBase) % 3);
        SetMode(index, mode, nullptr);
    }
}

void Application::Exit() {
    KillTimer(hwnd_, kTimerEnforce);
    KillTimer(hwnd_, kTimerAutoHide);
    KillTimer(hwnd_, kTimerUpdate);
    UnregisterHotkeys();
    engine_.Shutdown();  // gives every hidden taskbar back
    tray_.Remove();
    Config::WriteBootAttempts(0);
    Watchdog::SignalCleanExit();
    if (settings_) settings_->Destroy();
    DestroyWindow(hwnd_);
}

// ---------------------------------------------------------------------------
// Window procedure
// ---------------------------------------------------------------------------

LRESULT CALLBACK Application::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    Application* self = nullptr;
    if (message == WM_NCCREATE) {
        self = static_cast<Application*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<Application*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(message, wParam, lParam);
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Application::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == taskbarCreatedMsg_ && taskbarCreatedMsg_ != 0) {
        // Explorer (re)started: our icon and its old taskbars are gone.
        tray_.Recreate();
        RefreshMonitors();
        StartFastEnforce(15000);
        return 0;
    }

    switch (message) {
        case AppMsg::Tray:
            switch (LOWORD(lParam)) {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                case NIN_BALLOONUSERCLICK:
                    ShowSettings();
                    break;
                case WM_CONTEXTMENU:
                    ShowTrayMenu({GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)});
                    break;
            }
            return 0;

        case AppMsg::ShowSettings:
            ShowSettings();
            return 0;

        case AppMsg::Pause:
            SetPaused(true, true);
            return 0;

        case AppMsg::Exit:
            Exit();
            return 0;

        case AppMsg::SetStartup:
            // wParam: 0 = off, 1 = standard, 2 = fast boot (see main.cpp).
            return SetStartup(wParam != 0,
                              wParam == 2 ? StartupMethod::ScheduledTask : StartupMethod::RunKey,
                              HWND_MESSAGE)
                       ? 1
                       : 0;

        case AppMsg::UpdateDone:
            OnUpdateDone(reinterpret_cast<UpdateJob*>(lParam));
            return 0;

        case AppMsg::Enforce:
            // Coalesce bursts of WinEvents into one pass.
            if (!enforcePending_) {
                enforcePending_ = true;
                SetTimer(hwnd_, kTimerWorkArea, 30, nullptr);
            }
            return 0;

        case WM_HOTKEY:
            OnHotkey(static_cast<int>(wParam), LOWORD(lParam), HIWORD(lParam));
            return 0;

        case WM_TIMER:
            switch (wParam) {
                case kTimerEnforce:
                    if (!tray_.IsAdded()) tray_.Recreate();
                    Enforce();
                    if (fastEnforceUntil_ && static_cast<LONG>(GetTickCount() - fastEnforceUntil_) >= 0) {
                        fastEnforceUntil_ = 0;
                        SetTimer(hwnd_, kTimerEnforce, kEnforceSlowMs, nullptr);
                    }
                    break;
                case kTimerAutoHide:
                    engine_.AutoHideTick();
                    break;
                case kTimerBootOk:
                    KillTimer(hwnd_, kTimerBootOk);
                    Config::WriteBootAttempts(0);
                    ReconcileStartup();
                    break;
                case kTimerUpdate:
                    SetTimer(hwnd_, kTimerUpdate, kUpdateTimerMs, nullptr);
                    if (!pendingInstaller_.empty()) {
                        TryInstallPendingUpdate(false);
                    } else if (config_.autoUpdate && Now() - Config::ReadLastUpdateCheck() >= kUpdateIntervalSeconds) {
                        CheckForUpdates(false);
                    }
                    break;
                case kTimerDisplay:
                    KillTimer(hwnd_, kTimerDisplay);
                    RefreshMonitors();
                    StartFastEnforce(10000);
                    break;
                case kTimerWorkArea:
                    KillTimer(hwnd_, kTimerWorkArea);
                    Enforce();
                    break;
            }
            return 0;

        case WM_DISPLAYCHANGE:
            SetTimer(hwnd_, kTimerDisplay, 800, nullptr);
            return 0;

        case WM_SETTINGCHANGE:
            if (wParam == SPI_SETWORKAREA) {
                // Someone (usually Explorer) changed a work area; re-check soon.
                SetTimer(hwnd_, kTimerWorkArea, 300, nullptr);
            }
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMRESUMEAUTOMATIC) StartFastEnforce(10000);
            return TRUE;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wParam) {
                // Signing out / shutting down: nothing needs restoring, and
                // this must not count as a failed start.
                Config::WriteBootAttempts(0);
                Watchdog::SignalCleanExit();
            }
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}
