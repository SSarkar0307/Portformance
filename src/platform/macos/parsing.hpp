#pragma once

#include <array>
#include <string>
#include <string_view>

#include "core/types.hpp"

namespace portformance::macos {

// Shows an IPv6 address given in network byte order. The kernel keeps the
// number of the network interface inside link-local addresses, which is left out.
std::string format_ipv6(std::array<unsigned char, 16> bytes);

// Reads the command line from what the KERN_PROCARGS2 query returns. The
// environment variables that follow it are never included.
std::string parse_arguments(std::string_view content);

// Whether this is launchd, the kernel, or a service that the system or the
// user's login session needs.
bool is_core_process(const ProcessInfo& info);

}  // namespace portformance::macos
