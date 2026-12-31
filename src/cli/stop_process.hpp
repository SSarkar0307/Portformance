#pragma once

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <optional>
#include <string>

#include "core/stop.hpp"
#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance::cli {

struct StopTarget {
    Pid pid;
    // The port that should be free afterwards, or all of the process's ports.
    std::optional<std::uint16_t> port;
    // Without asking the process to exit first.
    bool force = false;
};

// How the user follows a stop and answers its questions.
struct StopDialog {
    std::ostream& out;
    std::ostream& err;
    std::function<bool(const std::string& question)> confirm;
    Sleep sleep = real_sleep;
    // The user agreed beforehand with --yes, so nothing is asked. That never
    // covers a forced stop after a polite one.
    bool agreed = false;
};

// Stops one process, with every warning and confirmation, and returns the exit
// code. `kill` and the dashboard both use this, so they ask the same questions.
int stop_process(Platform& platform, const StopTarget& target, const StopDialog& dialog);

}  // namespace portformance::cli
