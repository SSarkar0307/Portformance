#pragma once

#include <vector>

#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance {

// Lists ports with their owning processes, one entry per owner, ordered by
// port. Ports with an unreadable owner are kept, unless the filter asks for a
// PID or name that cannot be confirmed.
Result<std::vector<PortEntry>> list_ports(Platform& platform, const PortFilter& filter = {});

}  // namespace portformance
