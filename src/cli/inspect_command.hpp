#pragma once

#include <cstdint>
#include <iosfwd>

#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance::cli {

int run_inspect_port(Platform& platform, std::uint16_t port, bool json, std::ostream& out,
                     std::ostream& err);
int run_inspect_pid(Platform& platform, Pid pid, bool json, std::ostream& out, std::ostream& err);

}  // namespace portformance::cli
