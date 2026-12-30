#include "core/processes.hpp"

#include <algorithm>
#include <set>

#include "core/ports.hpp"

namespace portformance {
namespace {

Result<std::vector<PortEntry>> ports_of(const ProcessInfo& info,
                                        const Result<std::vector<PortEntry>>& all_ports) {
    if (!all_ports) return all_ports.problem();

    std::vector<PortEntry> ports;
    bool some_denied = false;
    for (const auto& entry : all_ports.value()) {
        if (entry.pid == Result<Pid>(info.pid)) ports.push_back(entry);
        if (entry.pid == Result<Pid>(Problem::PermissionDenied)) some_denied = true;
    }
    // An unreadable process may own one of the unmatched ports, so "none" could
    // be wrong. macOS shows the executable of every process, but not the rest.
    const auto denied = [](const Result<std::string>& field) {
        return !field && field.problem() == Problem::PermissionDenied;
    };
    const bool unreadable = denied(info.executable) || denied(info.working_directory);
    if (ports.empty() && some_denied && unreadable) return Problem::PermissionDenied;
    return ports;
}

Result<ProcessDetails> details_of(Platform& platform, Pid pid,
                                  const Result<std::vector<PortEntry>>& all_ports) {
    auto info = platform.process_info(pid);
    if (!info) return info.problem();

    const auto& parent = info.value().parent_pid;
    auto parent_name =
        parent ? platform.process_name(parent.value()) : Result<std::string>(parent.problem());
    auto ports = ports_of(info.value(), all_ports);
    return ProcessDetails{info.value(), std::move(parent_name), std::move(ports)};
}

}  // namespace

Result<PortInspection> inspect_port(Platform& platform, std::uint16_t port) {
    const auto all_ports = list_ports(platform);
    if (!all_ports) return all_ports.problem();

    PortInspection inspection;
    std::set<Pid> pids;
    for (const auto& entry : all_ports.value()) {
        if (entry.port != port) continue;
        if (entry.pid) {
            pids.insert(entry.pid.value());
        } else {
            inspection.unknown_owners.push_back(entry);
        }
    }
    for (const Pid pid : pids) {
        inspection.owners.push_back({pid, details_of(platform, pid, all_ports)});
    }
    return inspection;
}

Result<ProcessDetails> inspect_process(Platform& platform, Pid pid) {
    return details_of(platform, pid, list_ports(platform));
}

}  // namespace portformance
