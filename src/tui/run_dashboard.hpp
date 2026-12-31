#pragma once

#include "platform/platform.hpp"

namespace portformance::tui {

// Shows the live dashboard until the user quits, and returns the exit code.
// Needs a terminal.
int run_dashboard(Platform& platform);

}  // namespace portformance::tui
