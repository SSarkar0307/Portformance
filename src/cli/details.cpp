#include "cli/details.hpp"

#include <ctime>
#include <ostream>
#include <vector>

#include "cli/text.hpp"

namespace portformance::cli {
namespace {

std::string show_parent(const ProcessDetails& details) {
    const auto& parent = details.info.parent_pid;
    if (!parent) return std::string(to_string(parent.problem()));
    return std::to_string(parent.value()) + " (" + show(details.parent_name) + ")";
}

std::string show_ports(const Result<std::vector<PortEntry>>& ports) {
    if (!ports) return std::string(to_string(ports.problem()));
    if (ports.value().empty()) return "none";
    std::string text;
    for (const auto& entry : ports.value()) {
        if (!text.empty()) text += ", ";
        text += show_endpoint(entry);
    }
    return text;
}

bool is_denied(const Result<std::string>& field) {
    return !field && field.problem() == Problem::PermissionDenied;
}

}  // namespace

std::string format_time(const StartTime& start, bool utc) {
    const std::time_t seconds = std::chrono::system_clock::to_time_t(start.time);
    std::tm parts{};
#ifdef _WIN32
    if (utc) gmtime_s(&parts, &seconds);
    else localtime_s(&parts, &seconds);
#else
    if (utc) gmtime_r(&seconds, &parts);
    else localtime_r(&seconds, &parts);
#endif
    char text[32];
    std::strftime(text, sizeof text, utc ? "%Y-%m-%dT%H:%M:%SZ" : "%Y-%m-%d %H:%M:%S", &parts);
    return text;
}

std::string show(const Result<std::string>& field) {
    return field ? printable(field.value()) : std::string(to_string(field.problem()));
}

std::string show_endpoint(const PortEntry& entry) {
    const bool ipv6 = entry.address.find(':') != std::string::npos;
    return std::string(to_string(entry.protocol)) + " " +
           (ipv6 ? "[" + entry.address + "]" : entry.address) + ":" + std::to_string(entry.port);
}

PortColumns port_columns(const PortEntry& entry) {
    return {std::to_string(entry.port), std::string(to_string(entry.protocol)),
            entry.pid ? std::to_string(entry.pid.value()) : "-", show(entry.process_name),
            entry.address};
}

bool has_denied_field(const ProcessDetails& details) {
    const auto& info = details.info;
    return is_denied(info.name) || is_denied(info.executable) || is_denied(info.command_line) ||
           is_denied(info.working_directory) ||
           info.start_time == Result<StartTime>(Problem::PermissionDenied) ||
           info.parent_pid == Result<Pid>(Problem::PermissionDenied) ||
           (!details.ports && details.ports.problem() == Problem::PermissionDenied);
}

void print_unknown_owner(const PortEntry& entry, std::ostream& out) {
    out << show_endpoint(entry) << " is in use, but its process is not known: "
        << to_string(entry.pid.problem()) << '\n';
}

void print_details(const ProcessDetails& details, std::ostream& out) {
    const auto& info = details.info;
    out << "Name               " << show(info.name) << '\n'
        << "PID                " << info.pid << '\n'
        << "Executable         " << show(info.executable) << '\n'
        << "Command line       " << show(info.command_line) << '\n'
        << "Parent             " << show_parent(details) << '\n'
        << "Working directory  " << show(info.working_directory) << '\n'
        << "Started            "
        << (info.start_time ? format_time(info.start_time.value(), false)
                            : std::string(to_string(info.start_time.problem())))
        << '\n'
        << "Ports              " << show_ports(details.ports) << '\n';
}

}  // namespace portformance::cli
