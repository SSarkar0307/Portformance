#include "cli/inspect_command.hpp"

#include <algorithm>
#include <ctime>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include "cli/exit_code.hpp"
#include "cli/json.hpp"
#include "cli/text.hpp"
#include "core/processes.hpp"

namespace portformance::cli {
namespace {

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

bool is_denied(const Result<std::string>& field) {
    return !field && field.problem() == Problem::PermissionDenied;
}

bool has_denied_field(const ProcessDetails& details) {
    const auto& info = details.info;
    return is_denied(info.name) || is_denied(info.executable) || is_denied(info.command_line) ||
           is_denied(info.working_directory) ||
           info.start_time == Result<StartTime>(Problem::PermissionDenied) ||
           info.parent_pid == Result<Pid>(Problem::PermissionDenied) ||
           (!details.ports && details.ports.problem() == Problem::PermissionDenied);
}

void print_permission_hint(std::ostream& out, std::ostream& err) {
    out.flush();
    err << "\nSome details could not be read. Running with higher permissions may show them.\n";
}

nlohmann::ordered_json details_to_json(const ProcessDetails& details) {
    nlohmann::ordered_json item;
    // Why each null value is missing.
    auto problems = nlohmann::ordered_json::object();
    const auto set = [&](const char* key, const auto& field, const auto& convert) {
        item[key] = nullptr;
        if (field) {
            item[key] = convert(field.value());
        } else {
            problems[key] = to_string(field.problem());
        }
    };
    const auto same = [](const auto& value) { return value; };

    const auto& info = details.info;
    item["pid"] = info.pid;
    set("name", info.name, same);
    set("executable", info.executable, same);
    set("command_line", info.command_line, same);
    set("parent_pid", info.parent_pid, same);
    set("parent_name", details.parent_name, same);
    set("working_directory", info.working_directory, same);
    set("start_time", info.start_time,
        [](const StartTime& start) { return format_time(start, true); });
    set("ports", details.ports, [](const std::vector<PortEntry>& ports) {
        auto list = nlohmann::ordered_json::array();
        for (const auto& entry : ports) list.push_back(to_json(entry));
        return list;
    });
    item["problems"] = std::move(problems);
    return item;
}

nlohmann::ordered_json empty_report() {
    nlohmann::ordered_json report;
    report["processes"] = nlohmann::ordered_json::array();
    report["unknown_owners"] = nlohmann::ordered_json::array();
    return report;
}

int exit_code_for(Problem problem) {
    return problem == Problem::PermissionDenied ? kPermissionDenied : kFailure;
}

}  // namespace

int run_inspect_port(Platform& platform, std::uint16_t port, bool json, std::ostream& out,
                     std::ostream& err) {
    const auto result = inspect_port(platform, port);
    if (!result) {
        err << "portformance: could not list ports: " << to_string(result.problem()) << '\n';
        return exit_code_for(result.problem());
    }
    const auto& [owners, unknown_owners] = result.value();

    const bool any_shown =
        std::any_of(owners.begin(), owners.end(), [](const auto& owner) { return owner.details.ok(); });
    const bool any_denied =
        std::any_of(unknown_owners.begin(), unknown_owners.end(), [](const auto& entry) {
            return entry.pid.problem() == Problem::PermissionDenied;
        });

    if (json) {
        auto report = empty_report();
        for (const auto& owner : owners) {
            if (owner.details) {
                report["processes"].push_back(details_to_json(owner.details.value()));
            } else {
                nlohmann::ordered_json item;
                item["pid"] = owner.pid;
                item["problems"]["process"] = to_string(owner.details.problem());
                report["processes"].push_back(std::move(item));
            }
        }
        for (const auto& entry : unknown_owners) {
            report["unknown_owners"].push_back(to_json(entry));
        }
        print_json(report, out);
    } else if (result.value().port_is_free()) {
        err << "Nothing is using port " << port << ".\n";
    } else {
        bool hint = any_denied;
        if (owners.size() > 1) {
            out << owners.size() << " processes are using port " << port << ".\n\n";
        }
        bool first = true;
        for (const auto& owner : owners) {
            if (!first) out << '\n';
            first = false;
            if (owner.details) {
                print_details(owner.details.value(), out);
                hint = hint || has_denied_field(owner.details.value());
            } else {
                out << "PID " << owner.pid << ": " << to_string(owner.details.problem()) << '\n';
            }
        }
        for (const auto& entry : unknown_owners) {
            if (!first) out << '\n';
            first = false;
            out << show_endpoint(entry) << " is in use, but its process is not known: "
                << to_string(entry.pid.problem()) << '\n';
        }
        if (hint) print_permission_hint(out, err);
    }

    if (result.value().port_is_free()) return kNothingOnPort;
    if (any_shown) return kSuccess;
    return any_denied ? kPermissionDenied : kFailure;
}

int run_inspect_pid(Platform& platform, Pid pid, bool json, std::ostream& out, std::ostream& err) {
    const auto result = inspect_process(platform, pid);
    if (json) {
        auto report = empty_report();
        if (result) report["processes"].push_back(details_to_json(result.value()));
        print_json(report, out);
    }
    if (!result) {
        if (result.problem() == Problem::ProcessExited) {
            err << "There is no process with PID " << pid << ".\n";
        } else {
            err << "portformance: could not inspect PID " << pid << ": "
                << to_string(result.problem()) << '\n';
        }
        return exit_code_for(result.problem());
    }
    if (!json) {
        print_details(result.value(), out);
        if (has_denied_field(result.value())) print_permission_hint(out, err);
    }
    return kSuccess;
}

}  // namespace portformance::cli
