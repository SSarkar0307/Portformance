#include "cli/json.hpp"

#include <ostream>

namespace portformance::cli {

nlohmann::ordered_json to_json(const PortEntry& entry) {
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
    return item;
}

void print_json(const nlohmann::ordered_json& value, std::ostream& out) {
    // Names and paths can be invalid UTF-8, which would otherwise throw.
    out << value.dump(2, ' ', false, nlohmann::json::error_handler_t::replace) << '\n';
}

}  // namespace portformance::cli
