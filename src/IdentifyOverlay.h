// Shows a large monitor number on every display for a moment, like the
// "Identify" button in the Windows display settings.
#pragma once

#include <windows.h>

#include <vector>

#include "Monitors.h"

namespace IdentifyOverlay {
void Show(HINSTANCE instance, const std::vector<MonitorInfo>& monitors);
}
