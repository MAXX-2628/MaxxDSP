#pragma once

#include "RouterControl.hpp"

#include <functional>

namespace maxxdsp::tools {

struct WindowOptions {
    bool smoke = false;   // drive every control through window messages, then close (exit code = failures > 0)
    int dpiOverride = 0;  // 0 = use the monitor's DPI
    std::function<void()> onEndSession; // Windows is logging off / shutting down: save and restore, then return fast
};

// Creates the controller window and runs its message loop on the calling thread.
// `onTick` runs every 50 ms on that thread; returning false closes the window.
// Returns 0 on a normal close (smoke mode: 0 only when every check passed).
int runControlWindow(RouterControl& rc, std::function<bool()> onTick, const WindowOptions& opt = {});

} // namespace maxxdsp::tools
