#include "TaskbarEngine.h"

#include <shellapi.h>

#include <algorithm>
#include <cwchar>
#include <string>

TaskbarEngine* TaskbarEngine::instance_ = nullptr;

namespace {

// Auto-hide timing, in AutoHideTick() calls (the owner ticks every ~50 ms).
constexpr int kEnterTicks = 2;   // ~100 ms resting on the edge before the bar slides in
constexpr int kLeaveTicks = 10;  // ~500 ms away from the bar before it hides again
constexpr int kEdgeZone = 2;     // pixels at the screen edge that trigger the bar

// Circuit breaker: if Windows undoes our changes to one taskbar this many
// times within the window, stop fighting it (no flicker, no CPU burn) and
// leave it visible for a while before trying again.
constexpr int kFightLimit = 6;
constexpr DWORD kFightWindowMs = 10000;
constexpr DWORD kBackoffMs = 60000;

enum class Edge { Bottom, Top, Left, Right };

bool ClassIs(HWND hwnd, const wchar_t* name) {
    wchar_t cls[64] = {};
    return GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) > 0 && wcscmp(cls, name) == 0;
}

bool IsTaskbarWindow(HWND hwnd) {
    return ClassIs(hwnd, L"Shell_TrayWnd") || ClassIs(hwnd, L"Shell_SecondaryTrayWnd");
}

BOOL CALLBACK CollectTaskbar(HWND hwnd, LPARAM param) {
    if (IsTaskbarWindow(hwnd)) reinterpret_cast<std::vector<HWND>*>(param)->push_back(hwnd);
    return TRUE;
}

std::vector<HWND> FindTaskbars() {
    std::vector<HWND> bars;
    EnumWindows(CollectTaskbar, reinterpret_cast<LPARAM>(&bars));
    return bars;
}

bool WindowsAutoHideEnabled() {
    APPBARDATA abd{};
    abd.cbSize = sizeof(abd);
    return (SHAppBarMessage(ABM_GETSTATE, &abd) & ABS_AUTOHIDE) != 0;
}

Edge BarEdge(const RECT& monitor, const RECT& bar) {
    const int w = bar.right - bar.left, h = bar.bottom - bar.top;
    if (w >= h) return (bar.top - monitor.top < monitor.bottom - bar.bottom) ? Edge::Top : Edge::Bottom;
    return (bar.left - monitor.left < monitor.right - bar.right) ? Edge::Left : Edge::Right;
}

// The work area Windows would use with this taskbar visible.
RECT NaturalWorkArea(const RECT& monitor, HWND bar) {
    RECT work = monitor;
    if (!bar || WindowsAutoHideEnabled()) return work;
    RECT barRect{}, overlap{};
    if (!GetWindowRect(bar, &barRect) || !IntersectRect(&overlap, &barRect, &monitor)) return work;
    switch (BarEdge(monitor, overlap)) {
        case Edge::Bottom: work.bottom = overlap.top; break;
        case Edge::Top: work.top = overlap.bottom; break;
        case Edge::Left: work.left = overlap.right; break;
        case Edge::Right: work.right = overlap.left; break;
    }
    return work;
}

struct RelayoutContext {
    HMONITOR monitor;
    RECT oldWork;
    RECT newWork;
};

// Moves already-maximized windows on `monitor` so they fill the new work area,
// keeping each window's own frame offsets.
BOOL CALLBACK RelayoutMaximized(HWND hwnd, LPARAM param) {
    const auto* ctx = reinterpret_cast<const RelayoutContext*>(param);
    if (!IsWindowVisible(hwnd) || !IsZoomed(hwnd)) return TRUE;
    if (MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL) != ctx->monitor) return TRUE;
    RECT r{};
    if (!GetWindowRect(hwnd, &r)) return TRUE;
    const RECT n = {ctx->newWork.left + (r.left - ctx->oldWork.left),
                    ctx->newWork.top + (r.top - ctx->oldWork.top),
                    ctx->newWork.right + (r.right - ctx->oldWork.right),
                    ctx->newWork.bottom + (r.bottom - ctx->oldWork.bottom)};
    // Async: a hung application must never block us.
    SetWindowPos(hwnd, nullptr, n.left, n.top, n.right - n.left, n.bottom - n.top,
                 SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    return TRUE;
}

// Changes a monitor's work area WITHOUT broadcasting WM_SETTINGCHANGE.
// Broadcasting makes Explorer immediately re-show its taskbar and reset the
// work area (verified on Windows 11 build 26300), which turns into a
// hide/show fight. Instead, only the maximized windows on that monitor are
// resized directly. Returns true if the work area actually changed.
bool SetWorkArea(HMONITOR monitor, const RECT& desired) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(monitor, &mi) || EqualRect(&mi.rcWork, &desired)) return false;
    RECT rect = desired;
    if (!SystemParametersInfoW(SPI_SETWORKAREA, 0, &rect, 0)) return false;
    RelayoutContext ctx{monitor, mi.rcWork, desired};
    EnumWindows(RelayoutMaximized, reinterpret_cast<LPARAM>(&ctx));
    return true;
}

bool InTriggerZone(POINT pt, const RECT& monitor, Edge edge) {
    if (!PtInRect(&monitor, pt)) return false;
    switch (edge) {
        case Edge::Bottom: return pt.y >= monitor.bottom - kEdgeZone;
        case Edge::Top: return pt.y < monitor.top + kEdgeZone;
        case Edge::Left: return pt.x < monitor.left + kEdgeZone;
        case Edge::Right: return pt.x >= monitor.right - kEdgeZone;
    }
    return false;
}

std::wstring ProcessName(DWORD pid) {
    std::wstring name;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return name;
    wchar_t path[MAX_PATH] = {};
    DWORD size = ARRAYSIZE(path);
    if (QueryFullProcessImageNameW(process, 0, path, &size)) {
        const wchar_t* slash = wcsrchr(path, L'\\');
        name = slash ? slash + 1 : path;
    }
    CloseHandle(process);
    return name;
}

// True while the user is interacting with the shell around this taskbar
// (context menus, jump lists, Start, search, tray flyouts...). An auto-hide
// taskbar must stay visible during those interactions.
bool ShellInteractionActive(HWND bar) {
    DWORD barPid = 0;
    const DWORD barThread = GetWindowThreadProcessId(bar, &barPid);

    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    if (GetGUIThreadInfo(barThread, &gti) &&
        (gti.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE))) {
        return true;
    }

    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    if (fg == bar || GetAncestor(fg, GA_ROOTOWNER) == bar) return true;

    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid == barPid) {
        // Explorer also owns the desktop and File Explorer windows: those are not shell UI.
        static const wchar_t* const kNotShellUi[] = {L"CabinetWClass", L"ExploreWClass",
                                                     L"Progman", L"WorkerW", L"Shell_TrayWnd",
                                                     L"Shell_SecondaryTrayWnd"};
        for (const wchar_t* cls : kNotShellUi) {
            if (ClassIs(fg, cls)) return false;
        }
        return true;
    }

    static const wchar_t* const kShellHosts[] = {L"StartMenuExperienceHost.exe", L"SearchHost.exe",
                                                 L"SearchApp.exe", L"ShellExperienceHost.exe",
                                                 L"ShellHost.exe"};
    const std::wstring name = ProcessName(fgPid);
    for (const wchar_t* host : kShellHosts) {
        if (_wcsicmp(name.c_str(), host) == 0) return true;
    }
    return false;
}

// A game or video playing borderless full screen on this monitor should not be
// interrupted by the taskbar popping up when the mouse hits the edge.
bool FullscreenAppOn(HMONITOR monitor) {
    HWND fg = GetForegroundWindow();
    if (!fg || IsZoomed(fg) || ClassIs(fg, L"Progman") || ClassIs(fg, L"WorkerW")) return false;
    if (MonitorFromWindow(fg, MONITOR_DEFAULTTONULL) != monitor) return false;
    const LONG style = GetWindowLongW(fg, GWL_STYLE);
    if ((style & WS_CAPTION) == WS_CAPTION) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT rect{};
    if (!GetMonitorInfoW(monitor, &mi) || !GetWindowRect(fg, &rect)) return false;
    return rect.left <= mi.rcMonitor.left && rect.top <= mi.rcMonitor.top &&
           rect.right >= mi.rcMonitor.right && rect.bottom >= mi.rcMonitor.bottom;
}

}  // namespace

TaskbarEngine::TaskbarEngine() { instance_ = this; }

TaskbarEngine::~TaskbarEngine() {
    if (hook_) UnhookWinEvent(hook_);
    if (instance_ == this) instance_ = nullptr;
}

void TaskbarEngine::Initialize(HWND notifyWindow, UINT enforceMessage) {
    notifyWindow_ = notifyWindow;
    enforceMessage_ = enforceMessage;
    EnsureHook();
}

void TaskbarEngine::Shutdown() {
    paused_ = true;
    Enforce();  // with everything paused this hands every owned taskbar back
    if (hook_) {
        UnhookWinEvent(hook_);
        hook_ = nullptr;
        hookPid_ = 0;
    }
}

void TaskbarEngine::SetTargets(std::vector<MonitorTarget> targets) { targets_ = std::move(targets); }

void TaskbarEngine::SetPaused(bool paused) {
    paused_ = paused;
    Enforce();
}

TaskbarMode TaskbarEngine::ModeFor(HMONITOR monitor) const {
    for (const auto& t : targets_) {
        if (t.monitor == monitor) return t.mode;
    }
    return TaskbarMode::Visible;
}

void TaskbarEngine::EnsureHook() {
    HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
    DWORD pid = 0;
    if (tray) GetWindowThreadProcessId(tray, &pid);
    if (hook_ && pid == hookPid_) return;

    if (hook_) UnhookWinEvent(hook_);
    hook_ = nullptr;
    hookPid_ = 0;
    if (!pid) return;  // Explorer is not running (yet)

    // EVENT_OBJECT_CREATE..EVENT_OBJECT_SHOW, only for Explorer's process.
    hook_ = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr, OnWinEvent, pid, 0,
                            WINEVENT_OUTOFCONTEXT);
    if (hook_) hookPid_ = pid;
}

void CALLBACK TaskbarEngine::OnWinEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject,
                                        LONG idChild, DWORD, DWORD) {
    if (event == EVENT_OBJECT_DESTROY || idObject != OBJID_WINDOW || idChild != CHILDID_SELF ||
        !hwnd) {
        return;
    }
    TaskbarEngine* self = instance_;
    if (!self || !self->notifyWindow_ || !IsTaskbarWindow(hwnd)) return;
    PostMessageW(self->notifyWindow_, self->enforceMessage_, 0, 0);
}

void TaskbarEngine::Enforce() {
    EnsureHook();
    const bool windowsAutoHide = WindowsAutoHideEnabled();
    const std::vector<HWND> current = FindTaskbars();

    // Forget taskbars that no longer exist (monitor unplugged, Explorer restarted).
    for (auto it = bars_.begin(); it != bars_.end();) {
        if (std::find(current.begin(), current.end(), it->first) == current.end()) {
            it = bars_.erase(it);
        } else {
            ++it;
        }
    }

    for (HWND bar : current) {
        BarState& state = bars_[bar];
        state.monitor = MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST);

        TaskbarMode mode = paused_ ? TaskbarMode::Visible : ModeFor(state.monitor);
        // With Windows' own auto-hide on, every taskbar already behaves that way.
        if (mode == TaskbarMode::AutoHide && windowsAutoHide) mode = TaskbarMode::Visible;
        state.mode = mode;

        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(state.monitor, &mi)) continue;

        if (mode == TaskbarMode::Visible) {
            if (state.owned) {
                state.owned = false;
                state.peeking = false;
                ShowWindowAsync(bar, SW_SHOWNA);
                SetWorkArea(state.monitor, NaturalWorkArea(mi.rcMonitor, bar));
            }
            continue;
        }

        // Circuit breaker cooling down: leave this taskbar alone for now.
        if (state.backoffUntil != 0) {
            if (static_cast<LONG>(GetTickCount() - state.backoffUntil) < 0) continue;
            state.backoffUntil = 0;
            state.fights.clear();
        }

        if (mode == TaskbarMode::Hidden) state.peeking = false;
        const bool mustHide = !state.peeking && IsWindowVisible(bar);
        // Something (normally Explorer) undid our work since the last pass.
        if (state.owned && mustHide && RecordFight(state)) {
            BackOff(bar, state, mi.rcMonitor);
            continue;
        }
        if (mustHide) ShowWindowAsync(bar, SW_HIDE);
        const bool wasOwned = state.owned;
        state.owned = true;
        // While an auto-hide bar is peeking Explorer may reserve its space;
        // that is expected, so it is re-claimed after the bar hides and is not
        // counted as a fight.
        if (!state.peeking && SetWorkArea(state.monitor, mi.rcMonitor) && wasOwned &&
            mode == TaskbarMode::Hidden && RecordFight(state)) {
            BackOff(bar, state, mi.rcMonitor);
        }
    }
}

bool TaskbarEngine::RecordFight(BarState& state) {
    const DWORD now = GetTickCount();
    state.fights.push_back(now);
    while (!state.fights.empty() && now - state.fights.front() > kFightWindowMs) {
        state.fights.pop_front();
    }
    return static_cast<int>(state.fights.size()) >= kFightLimit;
}

void TaskbarEngine::BackOff(HWND bar, BarState& state, const RECT& monitorRect) {
    state.backoffUntil = GetTickCount() + kBackoffMs;
    if (state.backoffUntil == 0) state.backoffUntil = 1;
    state.owned = false;
    state.peeking = false;
    state.fights.clear();
    ShowWindowAsync(bar, SW_SHOWNA);
    SetWorkArea(state.monitor, NaturalWorkArea(monitorRect, bar));
    conflictNotice_ = true;
}

bool TaskbarEngine::ConsumeConflictNotice() {
    const bool notice = conflictNotice_;
    conflictNotice_ = false;
    return notice;
}

void TaskbarEngine::Peek(HWND bar, BarState& state, bool show) {
    state.peeking = show;
    state.enterTicks = 0;
    state.leaveTicks = 0;
    if (show) {
        ShowWindowAsync(bar, SW_SHOWNOACTIVATE);
        SetWindowPos(bar, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    } else {
        ShowWindowAsync(bar, SW_HIDE);
    }
}

void TaskbarEngine::AutoHideTick() {
    if (paused_) return;
    POINT pt{};
    if (!GetCursorPos(&pt)) return;

    for (auto& [bar, state] : bars_) {
        if (state.mode != TaskbarMode::AutoHide || !IsWindow(bar)) continue;
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT barRect{};
        if (!GetMonitorInfoW(state.monitor, &mi) || !GetWindowRect(bar, &barRect)) continue;

        if (!state.peeking) {
            if (InTriggerZone(pt, mi.rcMonitor, BarEdge(mi.rcMonitor, barRect)) &&
                !FullscreenAppOn(state.monitor)) {
                if (++state.enterTicks >= kEnterTicks) Peek(bar, state, true);
            } else {
                state.enterTicks = 0;
            }
        } else {
            RECT hot = barRect;
            InflateRect(&hot, 8, 8);
            if (PtInRect(&hot, pt) || ShellInteractionActive(bar)) {
                state.leaveTicks = 0;
            } else if (++state.leaveTicks >= kLeaveTicks) {
                Peek(bar, state, false);
            }
        }
    }
}

bool TaskbarEngine::WantsAutoHideTimer() const {
    if (paused_) return false;
    return std::any_of(bars_.begin(), bars_.end(),
                       [](const auto& entry) { return entry.second.mode == TaskbarMode::AutoHide; });
}

int TaskbarEngine::SuppressedCount() const {
    return static_cast<int>(std::count_if(bars_.begin(), bars_.end(), [](const auto& entry) {
        return entry.second.owned && entry.second.mode != TaskbarMode::Visible;
    }));
}

void TaskbarEngine::RestoreEverything() {
    for (HWND bar : FindTaskbars()) {
        HMONITOR monitor = MonitorFromWindow(bar, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!IsWindowVisible(bar)) ShowWindowAsync(bar, SW_SHOWNA);
        if (GetMonitorInfoW(monitor, &mi)) SetWorkArea(monitor, NaturalWorkArea(mi.rcMonitor, bar));
    }
}
