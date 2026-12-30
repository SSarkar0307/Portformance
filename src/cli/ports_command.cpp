#include "cli/ports_command.hpp"

#include <algorithm>
#include <array>
#include <ostream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "cli/exit_code.hpp"
#include "cli/text.hpp"
#include "core/ports.hpp"

namespace portformance::cli {
namespace {

void print_table(const std::vector<PortEntry>& entries, std::ostream& out) {
    using Row = std::array<std::string, 5>;
    std::vector<Row> rows{{"PORT", "PROTO", "PID", "PROCESS", "ADDRESS"}};
    for (const auto& entry : entries) {
        rows.push_back({std::to_string(entry.port), std::string(to_string(entry.protocol)),
                        entry.pid ? std::to_string(entry.pid.value()) : "-",
                        entry.process_name ? printable(entry.process_name.value())
                                           : std::string(to_string(entry.process_name.problem())),
                        entry.address});
    }

    std::array<std::size_t, 5> widths{};
    for (const auto& row : rows) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            widths[i] = std::max(widths[i], text_width(row[i]));
        }
    }
    for (const auto& row : rows) {
        for (std::size_t i = 0; i + 1 < row.size(); ++i) {
            out << row[i] << std::string(widths[i] - text_width(row[i]) + 2, ' ');
        }
        out << row.back() << '\n';
    }
}

void print_json(const std::vector<PortEntry>& entries, std::ostream& out) {
    auto list = nlohmann::ordered_json::array();
    for (const auto& entry : entries) {
        nlohmann::ordered_json item;
        item["protocol"] = entry.protocol == Protocol::Tcp ? "tcp" : "udp";
        item["address"] = entry.address;
        item["port"] = entry.port;
        item["pid"] = nullptr;
        item["process_name"] = nullptr;
        // Why a value above is null.
        item["problem"] = nullptr;
        if (entry.pid) item["pid"] = entry.pid.value();
        if (entry.process_name) {
            item["process_name"] = entry.process_name.value();
        } else {
            item["problem"] = to_string(entry.process_name.problem());
        }
        list.push_back(std::move(item));
    }
    // A process name can be invalid UTF-8, which would otherwise throw.
    out << list.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
}

}  // namespace

int run_ports(Platform& platform, const PortFilter& filter, bool json, std::ostream& out,
              std::ostream& err) {
    const auto result = list_ports(platform, filter);
    if (!result) {
        err << "portformance: could not list ports: " << to_string(result.problem()) << '\n';
        return result.problem() == Problem::PermissionDenied ? kPermissionDenied : kFailure;
    }

    const auto& entries = result.value();
    if (json) {
        print_json(entries, out);
    } else if (!entries.empty()) {
        print_table(entries, out);
        const bool hidden = std::any_of(entries.begin(), entries.end(), [](const auto& entry) {
            return entry.pid == Result<Pid>(Problem::PermissionDenied);
        });
        if (hidden) {
            // Keeps the hint below the table when both go to the same file.
            out.flush();
            err << "\nSome owners could not be read. Running with higher permissions may show "
                   "them.\n";
        }
    } else if (filter.port && !filter.pid && !filter.name && !filter.protocol) {
        err << "Nothing is using port " << *filter.port << ".\n";
    } else {
        err << "No matching ports.\n";
    }
    return entries.empty() && filter.port ? kNothingOnPort : kSuccess;
}

}  // namespace portformance::cli
