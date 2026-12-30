#pragma once

#include <iosfwd>

#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance::cli {

int run_ports(Platform& platform, const PortFilter& filter, bool json, std::ostream& out,
              std::ostream& err);

}  // namespace portformance::cli
