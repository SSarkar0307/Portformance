#pragma once

#include <vector>

#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance {

struct ProcessDetails {
    ProcessInfo info;
    Result<std::string> parent_name;
    // Every port the process holds, not only the one that was asked about.
    Result<std::vector<PortEntry>> ports;
};

struct PortInspection {
    // Ordered by PID. A process can exit before its details are read, and then
    // only its PID is known.
    struct Owner {
        Pid pid;
        Result<ProcessDetails> details;
    };
    std::vector<Owner> owners;
    // Uses of the port whose process could not be identified.
    std::vector<PortEntry> unknown_owners;

    bool port_is_free() const { return owners.empty() && unknown_owners.empty(); }
};

Result<PortInspection> inspect_port(Platform& platform, std::uint16_t port);
Result<ProcessDetails> inspect_process(Platform& platform, Pid pid);

}  // namespace portformance
