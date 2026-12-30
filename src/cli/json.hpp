#pragma once

#include <iosfwd>

#include <nlohmann/json.hpp>

#include "core/types.hpp"

namespace portformance::cli {

nlohmann::ordered_json to_json(const PortEntry& entry);

void print_json(const nlohmann::ordered_json& value, std::ostream& out);

}  // namespace portformance::cli
