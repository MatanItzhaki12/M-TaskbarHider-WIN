// M-TaskbarHider - hide or auto-hide the Windows taskbar on selected monitors.
//
// Command line:
//   (none)          start and open the settings window
//   --autostart     start silently in the notification area (used at sign-in)
//   --restore       show every taskbar again (pauses a running instance)
//   --watchdog PID  internal: crash failsafe companion process

#include <windows.h>

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>

#include <cwchar>

#include "Application.h"
#include "TaskbarEngine.h"
#include "Watchdog.h"

namespace {

constexpr wchar_t kInstanceMutex[] = L"Local\\M-TaskbarHider.Instance";

// Last line of defence inside the process: give the taskbars back before dying.
LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS*) {
    TaskbarEngine::RestoreEverything();
    return EXCEPTION_CONTINUE_SEARCH;
}

HWND FindRunningInstance() { return FindWindowW(kMainWindowClass, nullptr); }

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    bool autostart = false;
    bool restore = false;
    DWORD watchdogParent = 0;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--autostart") == 0) {
            autostart = true;
        } else if (_wcsicmp(argv[i], L"--restore") == 0) {
            restore = true;
        } else if (_wcsicmp(argv[i], L"--watchdog") == 0 && i + 1 < argc) {
            watchdogParent = wcstoul(argv[++i], nullptr, 10);
        }
    }
    if (argv) LocalFree(argv);

    if (watchdogParent != 0) return Watchdog::Run(watchdogParent);

    HANDLE mutex = CreateMutexW(nullptr, FALSE, kInstanceMutex);
    const bool alreadyRunning = GetLastError() == ERROR_ALREADY_EXISTS;

    if (restore) {
        if (HWND running = FindRunningInstance()) {
            SendMessageTimeoutW(running, AppMsg::Pause, 0, 0, SMTO_ABORTIFHUNG, 3000, nullptr);
        }
        TaskbarEngine::RestoreEverything();
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    if (alreadyRunning) {
        // Starting the app again is the way back to the settings window, even
        // when the taskbar holding its tray icon is hidden.
        if (!autostart) {
            if (HWND running = FindRunningInstance()) {
                DWORD pid = 0;
                GetWindowThreadProcessId(running, &pid);
                AllowSetForegroundWindow(pid);
                PostMessageW(running, AppMsg::ShowSettings, 0, 0);
            }
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    SetUnhandledExceptionFilter(OnUnhandledException);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_HOTKEY_CLASS | ICC_LINK_CLASS | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    int result = 0;
    {
        Application app(instance);
        result = app.Run(autostart);
    }

    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return result;
}
