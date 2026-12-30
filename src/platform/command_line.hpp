#pragma once

#include <string>
#include <string_view>

namespace portformance {

// Turns arguments that each end with a zero byte into one line, quoting those
// that would otherwise be ambiguous. Empty when there are no arguments.
std::string join_command_line(std::string_view arguments);

}  // namespace portformance
