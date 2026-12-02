// M-TaskbarHider - hide or auto-hide the Windows taskbar on selected monitors.
//
// Command line:
//   (none)          start and open the settings window
//   --autostart     start silently in the notification area (used at sign-in)
//   --restore       show every taskbar again (pauses a running instance)
//   --exit          close a running instance cleanly (restores its taskbars)
//   --startup MODE  set "Start with Windows": standard | fast | off
//   --watchdog PID  internal: crash failsafe companion process

#include <windows.h>

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>

#include <cwchar>
#include <string>

#include "Application.h"
#include "Config.h"
#include "Startup.h"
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

// Asks a running instance to exit and waits until it has.
int ExitRunningInstance() {
    HWND running = FindRunningInstance();
    if (!running) return 0;
    DWORD pid = 0;
    GetWindowThreadProcessId(running, &pid);
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    SendMessageTimeoutW(running, AppMsg::Exit, 0, 0, SMTO_ABORTIFHUNG, 5000, nullptr);
    DWORD wait = WAIT_OBJECT_0;
    if (process) {
        wait = WaitForSingleObject(process, 8000);
        CloseHandle(process);
    }
    return wait == WAIT_OBJECT_0 ? 0 : 1;
}

// --startup standard|fast|on|off. "on" enables startup but keeps the method
// already chosen (used by the installer so upgrades never downgrade fast boot).
// Forwarded to a running instance so its in-memory settings stay in sync;
// otherwise applied directly.
int ConfigureStartup(const wchar_t* mode) {
    WPARAM code;
    if (_wcsicmp(mode, L"off") == 0) {
        code = 0;
    } else if (_wcsicmp(mode, L"standard") == 0) {
        code = 1;
    } else if (_wcsicmp(mode, L"fast") == 0) {
        code = 2;
    } else if (_wcsicmp(mode, L"on") == 0) {
        Config current;
        current.Load();
        code = (current.startWithWindows && current.startupMethod == StartupMethod::ScheduledTask) ? 3 : 1;
    } else {
        return 2;
    }
    if (code == 3) return 0;  // fast boot already registered: nothing to do (and no UAC prompt)

    if (HWND running = FindRunningInstance()) {
        DWORD_PTR result = 0;
        if (!SendMessageTimeoutW(running, AppMsg::SetStartup, code, 0, SMTO_ABORTIFHUNG, 60000,
                                 &result)) {
            return 1;
        }
        return result ? 0 : 1;
    }

    Config config;
    config.Load();
    const StartupMethod method = code == 2 ? StartupMethod::ScheduledTask : StartupMethod::RunKey;
    if (!Startup::Apply(code != 0, method, Startup::CurrentExePath())) return 1;
    config.startWithWindows = code != 0;
    if (code != 0) config.startupMethod = method;
    config.Save();
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    bool autostart = false;
    bool restore = false;
    bool exitRequested = false;
    std::wstring startupMode;
    DWORD watchdogParent = 0;

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--autostart") == 0) {
            autostart = true;
        } else if (_wcsicmp(argv[i], L"--restore") == 0) {
            restore = true;
        } else if (_wcsicmp(argv[i], L"--exit") == 0) {
            exitRequested = true;
        } else if (_wcsicmp(argv[i], L"--startup") == 0 && i + 1 < argc) {
            startupMode = argv[++i];
        } else if (_wcsicmp(argv[i], L"--watchdog") == 0 && i + 1 < argc) {
            watchdogParent = wcstoul(argv[++i], nullptr, 10);
        }
    }
    if (argv) LocalFree(argv);

    if (watchdogParent != 0) return Watchdog::Run(watchdogParent);
    if (exitRequested) return ExitRunningInstance();
    if (!startupMode.empty()) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        const int rc = ConfigureStartup(startupMode.c_str());
        CoUninitialize();
        return rc;
    }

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
