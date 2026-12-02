// Crash failsafe: a tiny companion process (the same executable started with
// --watchdog <pid>) that waits for the main process to end. If the main
// process disappears without saying goodbye (crash, killed from Task Manager)
// the watchdog shows every taskbar again so the user is never left without one.
#pragma once

#include <windows.h>

namespace Watchdog {

void Launch();            // called by the main process at startup
void SignalCleanExit();   // called by the main process right before a normal exit
int Run(DWORD parentPid); // entry point of the watchdog process

}  // namespace Watchdog
