#pragma once

#include <array>
#include <iosfwd>
#include <string>

#include "core/processes.hpp"
#include "core/types.hpp"

namespace portformance::cli {

// Local time for people, or UTC in ISO 8601 for JSON.
std::string format_time(const StartTime& start, bool utc);

// For example "TCP 127.0.0.1:4000".
std::string show_endpoint(const PortEntry& entry);

// One line of the port table, as it is shown to people.
using PortColumns = std::array<std::string, 5>;
inline const PortColumns kPortTitles = {"PORT", "PROTO", "PID", "PROCESS", "ADDRESS"};
PortColumns port_columns(const PortEntry& entry);

// The value, or the reason it is missing.
std::string show(const Result<std::string>& field);

void print_details(const ProcessDetails& details, std::ostream& out);

}  // namespace portformance::cli
