#pragma once

namespace portformance::cli {

// Scripts rely on these values, so they must not change.
enum ExitCode : int {
    kSuccess = 0,
    kFailure = 1,
    kWrongUsage = 2,
    kNothingOnPort = 3,
    kPermissionDenied = 4,
};

}  // namespace portformance::cli
