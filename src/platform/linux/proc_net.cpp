#include "platform/linux/proc_net.hpp"

#include <arpa/inet.h>

#include <array>
#include <charconv>
#include <cstring>
#include <optional>
#include <sstream>
#include <string_view>

namespace portformance::linux_proc {
namespace {

constexpr unsigned kTcpListen = 0x0A;

template <typename T>
std::optional<T> parse_number(std::string_view text, int base) {
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
    return value;
}

// The kernel prints an address as 32-bit words in the machine's own byte order,
// so writing each word back to memory restores the network byte order.
std::optional<std::string> parse_address(std::string_view hex) {
    if (hex.size() != 8 && hex.size() != 32) return std::nullopt;

    std::array<unsigned char, 16> bytes{};
    for (std::size_t i = 0; i < hex.size() / 8; ++i) {
        const auto word = parse_number<std::uint32_t>(hex.substr(i * 8, 8), 16);
        if (!word) return std::nullopt;
        std::memcpy(bytes.data() + i * 4, &*word, 4);
    }

    char text[INET6_ADDRSTRLEN];
    const int family = hex.size() == 8 ? AF_INET : AF_INET6;
    if (!inet_ntop(family, bytes.data(), text, sizeof text)) return std::nullopt;
    return std::string(text);
}

std::optional<NetEntry> parse_line(const std::string& line, Protocol protocol) {
    // sl local remote state queues timer retransmits uid timeout inode ...
    std::istringstream fields(line);
    std::string slot, local, remote, state, queues, timer, retransmits, uid, timeout, inode;
    if (!(fields >> slot >> local >> remote >> state >> queues >> timer >> retransmits >> uid >>
          timeout >> inode)) {
        return std::nullopt;
    }

    const auto colon = local.find(':');
    if (colon == std::string::npos) return std::nullopt;

    const auto address = parse_address(std::string_view(local).substr(0, colon));
    const auto port = parse_number<std::uint16_t>(std::string_view(local).substr(colon + 1), 16);
    const auto state_code = parse_number<unsigned>(state, 16);
    const auto inode_number = parse_number<std::uint64_t>(inode, 10);
    if (!address || !port || !state_code || !inode_number) return std::nullopt;

    if (*port == 0) return std::nullopt;
    if (protocol == Protocol::Tcp && *state_code != kTcpListen) return std::nullopt;
    return NetEntry{*address, *port, *inode_number};
}

}  // namespace

std::vector<NetEntry> parse_net_table(std::istream& input, Protocol protocol) {
    std::vector<NetEntry> entries;
    std::string line;
    std::getline(input, line);  // Column titles.
    while (std::getline(input, line)) {
        if (auto entry = parse_line(line, protocol)) entries.push_back(std::move(*entry));
    }
    return entries;
}

}  // namespace portformance::linux_proc
