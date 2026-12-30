#pragma once

#include <cstdint>
#include <istream>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace portformance::linux_proc {

struct NetEntry {
    std::string address;
    std::uint16_t port;
    // Links the socket to the processes that hold it. 0 means it has none.
    std::uint64_t inode;

    friend bool operator==(const NetEntry&, const NetEntry&) = default;
};

// Reads one of /proc/net/{tcp,tcp6,udp,udp6}. TCP sockets that are not
// listening are left out, and so are lines that cannot be understood.
std::vector<NetEntry> parse_net_table(std::istream& input, Protocol protocol);

}  // namespace portformance::linux_proc
