#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace portformance::cli {

// Runs the program and returns its exit code. `args` excludes the program name.
int run(std::vector<std::string> args, std::ostream& out, std::ostream& err);

}  // namespace portformance::cli
