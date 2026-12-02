// Applies the per-monitor taskbar modes to Explorer's taskbar windows.
//
// Windows draws one taskbar window per monitor: "Shell_TrayWnd" on the primary
// display and "Shell_SecondaryTrayWnd" on every other display. The engine hides
// those windows individually and gives the space they reserved (the monitor's
// "work area") back to applications. Explorer occasionally re-shows taskbars,
// so a WinEvent hook and a periodic check re-apply the desired state.
#pragma once

#include <windows.h>

#include <deque>
#include <map>
#include <vector>

#include "Config.h"

struct MonitorTarget {
    HMONITOR monitor = nullptr;
    TaskbarMode mode = TaskbarMode::Visible;
};

class TaskbarEngine {
public:
    TaskbarEngine();
    ~TaskbarEngine();
    TaskbarEngine(const TaskbarEngine&) = delete;
    TaskbarEngine& operator=(const TaskbarEngine&) = delete;

    // `enforceMessage` is posted to `notifyWindow` whenever Explorer shows or
    // creates a taskbar window, so the owner can call Enforce() promptly.
    void Initialize(HWND notifyWindow, UINT enforceMessage);
    // Restores every taskbar this engine touched and stops watching Explorer.
    void Shutdown();

    void SetTargets(std::vector<MonitorTarget> targets);
    void SetPaused(bool paused);
    bool IsPaused() const { return paused_; }

    void Enforce();       // bring every taskbar to its desired state
    void AutoHideTick();  // drive the hover logic of auto-hide monitors
    bool WantsAutoHideTimer() const;
    int SuppressedCount() const;  // taskbars currently hidden by us
    // True once after the circuit breaker gave up on a taskbar.
    bool ConsumeConflictNotice();

    // Stateless emergency restore: shows every taskbar and recomputes every
    // work area. Used by the watchdog, the crash handler and --restore.
    static void RestoreEverything();

private:
    struct BarState {
        HMONITOR monitor = nullptr;
        TaskbarMode mode = TaskbarMode::Visible;
        bool owned = false;    // we hid it and must give it back
        bool peeking = false;  // auto-hide: currently shown because of the mouse
        int enterTicks = 0;
        int leaveTicks = 0;
        std::deque<DWORD> fights;  // times Windows undid our changes
        DWORD backoffUntil = 0;    // circuit breaker: leave alone until then
    };

    TaskbarMode ModeFor(HMONITOR monitor) const;
    bool RecordFight(BarState& state);
    void BackOff(HWND bar, BarState& state, const RECT& monitorRect);
    void EnsureHook();
    void Peek(HWND bar, BarState& state, bool show);
    static void CALLBACK OnWinEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject,
                                    LONG idChild, DWORD, DWORD);

    HWND notifyWindow_ = nullptr;
    UINT enforceMessage_ = 0;
    std::vector<MonitorTarget> targets_;
    std::map<HWND, BarState> bars_;
    bool paused_ = false;
    bool conflictNotice_ = false;
    HWINEVENTHOOK hook_ = nullptr;
    DWORD hookPid_ = 0;

    static TaskbarEngine* instance_;
};
