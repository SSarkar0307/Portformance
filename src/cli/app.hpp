#pragma once

#include <iosfwd>
#include <string>
#include <vector>

#include "platform/platform.hpp"

namespace portformance::cli {

// Runs the program and returns its exit code. `args` excludes the program name.
// `platform` is null when this operating system is not supported.
int run(std::vector<std::string> args, Platform* platform, std::ostream& out, std::ostream& err);

}  // namespace portformance::cli
