#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

#include "core/processes.hpp"
#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance {

// Stopping a process takes four steps, and the commands and the dashboard use
// the same ones:
//
//   1. prepare_stop()          refuses protected processes
//   2. ask the user, showing the plan and whether the stop is forced
//   3. request_stop()          checks that it is still the same process
//      wait_for_exit()         a force stop goes back to step 2
//   4. ports_still_in_use()    reports whether the ports are free

inline constexpr std::chrono::seconds kExitTimeout{5};

enum class StopRefusal {
    Itself,
    SystemProcess,
    NotRunning,
    PermissionDenied,
    // Without a start time, a reused PID could not be detected.
    CannotIdentify,
};

std::string_view to_string(StopRefusal refusal);

using PrepareResult = std::variant<class StopPlan, StopRefusal>;

// Refuses to stop Portformance itself and core system processes. With a port,
// only that port is checked after the stop. Without one, all of the process's
// ports are.
PrepareResult prepare_stop(Platform& platform, Pid pid, std::optional<std::uint16_t> port = {});

// A process that may be stopped once the user agrees. Only prepare_stop() can
// make one, so its checks cannot be skipped.
class StopPlan {
public:
    const ProcessDetails& process() const { return process_; }
    Pid pid() const { return process_.info.pid; }
    const StartTime& start_time() const { return process_.info.start_time.value(); }

    // This system cannot ask a process to exit, so the user must be told that
    // the stop is forced before confirming.
    bool force_only() const { return force_only_; }

    // The process serves container ports, so stopping it may affect other
    // containers.
    bool owned_by_docker() const { return owned_by_docker_; }

    // The ports that should be free afterwards, or why they are not known.
    const Result<std::vector<PortEntry>>& ports() const { return ports_; }

private:
    friend PrepareResult prepare_stop(Platform&, Pid, std::optional<std::uint16_t>);
    explicit StopPlan(ProcessDetails process) : process_(std::move(process)) {}

    ProcessDetails process_;
    Result<std::vector<PortEntry>> ports_ = Problem::Unavailable;
    bool force_only_ = false;
    bool owned_by_docker_ = false;
};

enum class StopRequest {
    Sent,
    AlreadyExited,
    // The PID now belongs to another process, so nothing was stopped.
    ProcessChanged,
    // This system can only force a stop, and a polite one was requested.
    NeedsForce,
    PermissionDenied,
    Failed,
};

// Call only after the user has confirmed this plan with this method. Never
// turns a polite stop into a forced one.
StopRequest request_stop(Platform& platform, const StopPlan& plan, StopMethod method);

using Sleep = std::function<void(std::chrono::milliseconds)>;
void real_sleep(std::chrono::milliseconds duration);

// Returns true as soon as the process is gone, or false after the timeout.
bool wait_for_exit(Platform& platform, const StopPlan& plan,
                   std::chrono::milliseconds timeout = kExitTimeout,
                   const Sleep& sleep = real_sleep);

// Whoever uses the plan's ports now, which is empty when they are free, or the
// problem when that is not known. Waits a moment first, because some tools
// restart a process as soon as it stops.
Result<std::vector<PortEntry>> ports_still_in_use(Platform& platform, const StopPlan& plan,
                                                  const Sleep& sleep = real_sleep);

}  // namespace portformance
