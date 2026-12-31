#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace portformance {

// One running process, opened so that it can be stopped. Where the system
// allows it, this keeps referring to the same process even if its PID is reused.
class ProcessHandle {
public:
    virtual ~ProcessHandle() = default;

    // ProcessExited once the process has ended, even if the system still keeps
    // a record of it.
    virtual Result<StartTime> start_time() = 0;

    // Returns the problem, or nothing when the request was delivered. Does not
    // wait for the process to end.
    virtual std::optional<Problem> stop(StopMethod method) = 0;
};

// The only way the core talks to the operating system. Each supported system
// has one implementation, and the unit tests use a fake one. The dashboard calls
// it from two threads at once, so the implementations must allow that.
class Platform {
public:
    virtual ~Platform() = default;

    // Every listening TCP socket and every bound UDP socket. A socket whose
    // owner cannot be read is still included, with the reason in `owners`.
    virtual Result<std::vector<Socket>> list_sockets() = 0;

    // Just the name. Listing ports needs this for every owner, so it must be
    // cheaper than process_info().
    virtual Result<std::string> process_name(Pid pid) = 0;

    // Fails only when nothing is known about the process. Otherwise each field
    // carries its own problem.
    virtual Result<ProcessInfo> process_info(Pid pid) = 0;

    // The PID of this program.
    virtual Pid own_pid() = 0;

    // Whether the system would break without this process.
    virtual bool is_system_process(const ProcessInfo& info) = 0;

    // False where a stop is always forced.
    virtual bool can_stop_politely() = 0;

    virtual Result<std::unique_ptr<ProcessHandle>> open_process(Pid pid) = 0;
};

// The implementation for this operating system, or null if there is none yet.
std::unique_ptr<Platform> make_platform();

}  // namespace portformance
