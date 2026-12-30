#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace portformance {

// The only way the core talks to the operating system. Each supported system
// has one implementation, and the unit tests use a fake one.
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
};

// The implementation for this operating system, or null if there is none yet.
std::unique_ptr<Platform> make_platform();

}  // namespace portformance
