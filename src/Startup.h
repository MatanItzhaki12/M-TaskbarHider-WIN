// "Start with Windows" support: a standard Run-key entry, or a Task Scheduler
// logon task that starts immediately at sign-in without the startup-app delay.
#pragma once

#include <windows.h>

#include <string>

#include "Config.h"

namespace Startup {

std::wstring CurrentExePath();

// True when the executable lives somewhere that may not be reachable at
// sign-in (network share, mapped drive, removable disk).
bool IsOnUnreliableDrive(const std::wstring& path);
// %LOCALAPPDATA%\Programs\M-TaskbarHider\M-TaskbarHider.exe
std::wstring LocalInstallPath();
// Copies the running executable to LocalInstallPath(). Returns success.
bool CopyToLocalInstall(std::wstring* installedPath);

bool SetRunKey(bool enable, const std::wstring& exePath);
bool RunKeyMatches(const std::wstring& exePath);

// Usually works without admin rights; if Windows refuses, retries with a UAC prompt.
bool SetScheduledTask(bool enable, const std::wstring& exePath);

bool ScheduledTaskExists();
bool RunKeyExists();

// What is actually registered right now (the task wins if both exist).
struct State {
    bool enabled = false;
    StartupMethod method = StartupMethod::RunKey;
};
State Detect();

// Makes exactly one startup mechanism active (or none when !enabled),
// removing the other one. Shared by the settings window and the command line.
bool Apply(bool enabled, StartupMethod method, const std::wstring& exePath);

}  // namespace Startup
