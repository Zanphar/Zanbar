#pragma once

#include <windows.h>

namespace wb {

// "Restart after crash": a hidden copy of this executable (started with
// --watchdog <pid>) waits for ZanBar and relaunches it when it disappears
// without a clean exit, which covers a crash, Task Manager's End process and
// taskkill /F. A normal quit, or turning the setting off, tells the helper to
// stand down instead.
bool StartRestartWatchdog();
void StopRestartWatchdog();

// True while this instance's helper is alive. Settings uses it to say when the
// guard has stopped instead of showing a setting that is no longer in force.
bool RestartWatchdogRunning();

// Entry point for the helper process; returns an exit code for main().
int RunRestartWatchdog(unsigned long parentPid);

}  // namespace wb
