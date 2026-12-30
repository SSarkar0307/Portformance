#pragma once

#include <cstdint>
#include <iosfwd>
#include <optional>

#include "cli/app.hpp"
#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance::cli {

struct KillOptions {
    // Exactly one of these two is set.
    std::optional<std::uint16_t> port;
    std::optional<Pid> pid;
    bool force = false;
    bool yes = false;
};

int run_kill(Platform& platform, const KillOptions& options, const Terminal& terminal,
             std::ostream& out, std::ostream& err);

}  // namespace portformance::cli
