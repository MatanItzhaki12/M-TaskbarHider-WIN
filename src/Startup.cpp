#include "Startup.h"

#include <shellapi.h>
#include <shlobj.h>

namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

// The Run-key value and the task share one name. Tests override it with the
// MTH_STARTUP_NAME environment variable so they never touch the real entries.
const std::wstring& EntryName() {
    static const std::wstring name = [] {
        wchar_t value[128] = {};
        const DWORD len = GetEnvironmentVariableW(L"MTH_STARTUP_NAME", value, ARRAYSIZE(value));
        return (len > 0 && len < ARRAYSIZE(value)) ? std::wstring(value) : std::wstring(L"M-TaskbarHider");
    }();
    return name;
}

std::wstring StartupCommand(const std::wstring& exePath) {
    return L"\"" + exePath + L"\" --autostart";
}

std::wstring XmlEscape(const std::wstring& text) {
    std::wstring out;
    for (wchar_t c : text) {
        switch (c) {
            case L'&': out += L"&amp;"; break;
            case L'<': out += L"&lt;"; break;
            case L'>': out += L"&gt;"; break;
            case L'"': out += L"&quot;"; break;
            default: out += c; break;
        }
    }
    return out;
}

std::wstring SchtasksPath() {
    wchar_t dir[MAX_PATH] = {};
    GetSystemDirectoryW(dir, ARRAYSIZE(dir));
    return std::wstring(dir) + L"\\schtasks.exe";
}

// Runs a console tool hidden and returns its exit code (or -1 on failure).
DWORD RunHidden(const std::wstring& file, const std::wstring& args, bool elevated) {
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    sei.lpVerb = elevated ? L"runas" : L"open";
    sei.lpFile = file.c_str();
    sei.lpParameters = args.c_str();
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) return static_cast<DWORD>(-1);
    WaitForSingleObject(sei.hProcess, 30000);
    DWORD code = static_cast<DWORD>(-1);
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    return code;
}

// Try without elevation first, then ask for it.
bool RunSchtasks(const std::wstring& args) {
    if (RunHidden(SchtasksPath(), args, false) == 0) return true;
    return RunHidden(SchtasksPath(), args, true) == 0;
}

std::wstring CurrentUser() {
    wchar_t domain[256] = {}, user[256] = {};
    GetEnvironmentVariableW(L"USERDOMAIN", domain, ARRAYSIZE(domain));
    DWORD size = ARRAYSIZE(user);
    GetUserNameW(user, &size);
    return domain[0] ? std::wstring(domain) + L"\\" + user : std::wstring(user);
}

bool WriteUtf16File(const std::wstring& path, const std::wstring& text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const wchar_t bom = 0xFEFF;
    DWORD written = 0;
    bool ok = WriteFile(file, &bom, sizeof(bom), &written, nullptr) &&
              WriteFile(file, text.data(), static_cast<DWORD>(text.size() * sizeof(wchar_t)),
                        &written, nullptr);
    CloseHandle(file);
    return ok;
}

std::wstring TaskXml(const std::wstring& exePath) {
    const std::wstring user = XmlEscape(CurrentUser());
    return LR"(<?xml version="1.0" encoding="UTF-16"?>
<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <RegistrationInfo>
    <Description>Starts M-TaskbarHider as soon as you sign in.</Description>
  </RegistrationInfo>
  <Triggers>
    <LogonTrigger>
      <Enabled>true</Enabled>
      <UserId>)" + user + LR"(</UserId>
    </LogonTrigger>
  </Triggers>
  <Principals>
    <Principal id="Author">
      <UserId>)" + user + LR"(</UserId>
      <LogonType>InteractiveToken</LogonType>
      <RunLevel>LeastPrivilege</RunLevel>
    </Principal>
  </Principals>
  <Settings>
    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>
    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>
    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>
    <AllowHardTerminate>true</AllowHardTerminate>
    <StartWhenAvailable>false</StartWhenAvailable>
    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>
    <IdleSettings>
      <StopOnIdleEnd>false</StopOnIdleEnd>
      <RestartOnIdle>false</RestartOnIdle>
    </IdleSettings>
    <AllowStartOnDemand>true</AllowStartOnDemand>
    <Enabled>true</Enabled>
    <Hidden>false</Hidden>
    <RunOnlyIfIdle>false</RunOnlyIfIdle>
    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>
    <Priority>4</Priority>
  </Settings>
  <Actions Context="Author">
    <Exec>
      <Command>)" + XmlEscape(exePath) + LR"(</Command>
      <Arguments>--autostart</Arguments>
    </Exec>
  </Actions>
</Task>
)";
}

}  // namespace

namespace Startup {

std::wstring CurrentExePath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        DWORD len = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (len < path.size()) {
            path.resize(len);
            return path;
        }
        path.resize(path.size() * 2);
    }
}

bool IsOnUnreliableDrive(const std::wstring& path) {
    if (path.size() < 3 || path.rfind(L"\\\\", 0) == 0) return true;  // UNC path
    const std::wstring root = path.substr(0, 3);
    const UINT type = GetDriveTypeW(root.c_str());
    return type == DRIVE_REMOTE || type == DRIVE_REMOVABLE || type == DRIVE_CDROM;
}

std::wstring LocalInstallPath() {
    std::wstring dir;
    PWSTR local = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local))) {
        dir = local;
        CoTaskMemFree(local);
    }
    return dir + L"\\Programs\\M-TaskbarHider\\M-TaskbarHider.exe";
}

bool CopyToLocalInstall(std::wstring* installedPath) {
    const std::wstring target = LocalInstallPath();
    const std::wstring dir = target.substr(0, target.find_last_of(L'\\'));
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (!CopyFileW(CurrentExePath().c_str(), target.c_str(), FALSE)) return false;
    if (installedPath) *installedPath = target;
    return true;
}

bool SetRunKey(bool enable, const std::wstring& exePath) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LSTATUS status;
    if (enable) {
        const std::wstring command = StartupCommand(exePath);
        status = RegSetValueExW(key, EntryName().c_str(), 0, REG_SZ,
                                reinterpret_cast<const BYTE*>(command.c_str()),
                                static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        status = RegDeleteValueW(key, EntryName().c_str());
        if (status == ERROR_FILE_NOT_FOUND) status = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

bool RunKeyMatches(const std::wstring& exePath) {
    wchar_t value[2048] = {};
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, EntryName().c_str(), RRF_RT_REG_SZ, nullptr, value, &size) !=
        ERROR_SUCCESS) {
        return false;
    }
    return _wcsicmp(value, StartupCommand(exePath).c_str()) == 0;
}

bool ScheduledTaskExists() {
    return RunHidden(SchtasksPath(), L"/Query /TN \"" + EntryName() + L"\"", false) == 0;
}

bool RunKeyExists() {
    DWORD size = 0;
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, EntryName().c_str(), RRF_RT_REG_SZ, nullptr,
                        nullptr, &size) == ERROR_SUCCESS;
}

State Detect() {
    State state;
    if (ScheduledTaskExists()) {
        state.enabled = true;
        state.method = StartupMethod::ScheduledTask;
    } else if (RunKeyExists()) {
        state.enabled = true;
        state.method = StartupMethod::RunKey;
    }
    return state;
}

bool SetScheduledTask(bool enable, const std::wstring& exePath) {
    const std::wstring name = L"\"" + EntryName() + L"\"";
    if (!enable) {
        // Nothing to delete is a success too.
        if (!ScheduledTaskExists()) return true;
        return RunSchtasks(L"/Delete /TN " + name + L" /F");
    }

    wchar_t tempDir[MAX_PATH] = {};
    GetTempPathW(ARRAYSIZE(tempDir), tempDir);
    const std::wstring xmlPath = std::wstring(tempDir) + EntryName() + L"-task.xml";
    if (!WriteUtf16File(xmlPath, TaskXml(exePath))) return false;
    const bool ok = RunSchtasks(L"/Create /TN " + name + L" /XML \"" + xmlPath + L"\" /F");
    DeleteFileW(xmlPath.c_str());
    return ok;
}

bool Apply(bool enabled, StartupMethod method, const std::wstring& exePath) {
    if (!enabled) {
        const bool runKeyOk = SetRunKey(false, exePath);
        const bool taskOk = SetScheduledTask(false, exePath);
        return runKeyOk && taskOk;
    }
    if (method == StartupMethod::RunKey) {
        if (!SetRunKey(true, exePath)) return false;
        SetScheduledTask(false, exePath);  // best effort
        return true;
    }
    if (!SetScheduledTask(true, exePath)) return false;
    SetRunKey(false, exePath);
    return true;
}

}  // namespace Startup
