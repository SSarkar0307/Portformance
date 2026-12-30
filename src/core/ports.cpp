#include "core/ports.hpp"

#include <algorithm>
#include <map>
#include <string_view>
#include <tuple>

namespace portformance {
namespace {

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool contains_ignoring_case(std::string_view text, std::string_view part) {
    return std::search(text.begin(), text.end(), part.begin(), part.end(),
                       [](char a, char b) { return lower(a) == lower(b); }) != text.end() ||
           part.empty();
}

// Unknown owners sort before known ones.
auto sort_key(const PortEntry& entry) {
    return std::make_tuple(entry.port, entry.protocol, std::string_view(entry.address),
                           entry.pid.ok(), entry.pid.ok() ? entry.pid.value() : Pid{0});
}

}  // namespace

Result<std::vector<PortEntry>> list_ports(Platform& platform, const PortFilter& filter) {
    const auto sockets = platform.list_sockets();
    if (!sockets) return sockets.problem();

    // One process often owns many ports, so look each name up once.
    std::map<Pid, Result<std::string>> names;
    const auto name_of = [&](Pid pid) -> const Result<std::string>& {
        auto found = names.find(pid);
        if (found == names.end()) found = names.emplace(pid, platform.process_name(pid)).first;
        return found->second;
    };

    std::vector<PortEntry> entries;
    for (const Socket& socket : sockets.value()) {
        if (filter.port && socket.port != *filter.port) continue;
        if (filter.protocol && socket.protocol != *filter.protocol) continue;

        const auto add = [&](Result<Pid> pid, Result<std::string> name) {
            entries.push_back({socket.protocol, socket.address, socket.port, std::move(pid),
                               std::move(name)});
        };

        if (!socket.owners || socket.owners.value().empty()) {
            if (filter.pid || filter.name) continue;
            const Problem problem =
                socket.owners ? Problem::Unavailable : socket.owners.problem();
            add(problem, problem);
            continue;
        }

        for (const Pid pid : socket.owners.value()) {
            if (filter.pid && pid != *filter.pid) continue;
            const auto& name = name_of(pid);
            if (filter.name && !(name && contains_ignoring_case(name.value(), *filter.name))) {
                continue;
            }
            add(pid, name);
        }
    }

    std::stable_sort(entries.begin(), entries.end(), [](const PortEntry& a, const PortEntry& b) {
        return sort_key(a) < sort_key(b);
    });
    // A process can open the same address and port more than once.
    entries.erase(std::unique(entries.begin(), entries.end()), entries.end());
    return entries;
}

}  // namespace portformance
