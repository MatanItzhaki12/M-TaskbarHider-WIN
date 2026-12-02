#include "Watchdog.h"

#include <string>
#include <vector>

#include "Startup.h"
#include "TaskbarEngine.h"

namespace {

HANDLE g_cleanExitEvent = nullptr;

std::wstring EventName(DWORD pid) {
    return L"Local\\M-TaskbarHider.CleanExit." + std::to_wstring(pid);
}

}  // namespace

namespace Watchdog {

void Launch() {
    const DWORD pid = GetCurrentProcessId();
    g_cleanExitEvent = CreateEventW(nullptr, TRUE, FALSE, EventName(pid).c_str());
    if (!g_cleanExitEvent) return;

    const std::wstring exe = Startup::CurrentExePath();
    const std::wstring command = L"\"" + exe + L"\" --watchdog " + std::to_wstring(pid);
    std::vector<wchar_t> buffer(command.begin(), command.end());
    buffer.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe.c_str(), buffer.data(), nullptr, nullptr, FALSE,
                       BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

void SignalCleanExit() {
    if (g_cleanExitEvent) SetEvent(g_cleanExitEvent);
}

int Run(DWORD parentPid) {
    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, parentPid);
    if (!parent) return 1;
    HANDLE cleanExit = OpenEventW(SYNCHRONIZE, FALSE, EventName(parentPid).c_str());
    if (!cleanExit) {
        CloseHandle(parent);
        return 1;
    }

    // Sleep with the smallest possible footprint.
    SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));

    // The event comes first so a clean exit wins if both are signalled at once.
    HANDLE handles[2] = {cleanExit, parent};
    const DWORD result = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
    if (result == WAIT_OBJECT_0 + 1) {
        TaskbarEngine::RestoreEverything();
    }

    CloseHandle(cleanExit);
    CloseHandle(parent);
    return 0;
}

}  // namespace Watchdog
