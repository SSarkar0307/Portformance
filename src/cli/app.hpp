#pragma once

#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

#include "core/stop.hpp"
#include "platform/platform.hpp"

namespace portformance::cli {

struct Terminal {
    // Where to read answers from, or null when nobody is there to answer.
    std::istream* input = nullptr;
    Sleep sleep = real_sleep;
    // Opens the dashboard and returns the exit code. Empty when there is no
    // screen to show it on.
    std::function<int(Platform&)> dashboard = {};
};

// Runs the program and returns its exit code. `args` excludes the program name.
// `platform` is null when this operating system is not supported.
int run(std::vector<std::string> args, Platform* platform, std::ostream& out, std::ostream& err,
        const Terminal& terminal = {});

}  // namespace portformance::cli
