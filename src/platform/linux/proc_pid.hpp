#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/types.hpp"

namespace portformance::linux_proc {

struct Stat {
    // 0 when the process has no parent that is visible from here.
    Pid parent_pid;
    // Clock ticks between boot and the start of the process.
    std::uint64_t start_ticks;
};

// Reads the content of /proc/PID/stat.
std::optional<Stat> parse_stat(std::string_view content);

// Turns the content of /proc/PID/cmdline into one line, quoting arguments
// that would otherwise be ambiguous. Empty when there is no command line.
std::string join_command_line(std::string_view content);

}  // namespace portformance::linux_proc
