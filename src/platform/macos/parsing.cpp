#include "platform/macos/parsing.hpp"

#include <arpa/inet.h>

#include <algorithm>
#include <cstring>
#include <iterator>

#include "platform/command_line.hpp"

namespace portformance::macos {

std::string format_ipv6(std::array<unsigned char, 16> bytes) {
    const bool link_local = bytes[0] == 0xfe && (bytes[1] & 0xc0) == 0x80;
    const bool link_local_multicast = bytes[0] == 0xff && (bytes[1] & 0x0f) == 0x02;
    if (link_local || link_local_multicast) bytes[2] = bytes[3] = 0;

    char text[INET6_ADDRSTRLEN];
    return inet_ntop(AF_INET6, bytes.data(), text, sizeof text) ? text : "";
}

std::string parse_arguments(std::string_view content) {
    // The number of arguments, the path of the program, zero bytes as padding,
    // the arguments, and then the environment.
    int count = 0;
    if (content.size() < sizeof count) return {};
    std::memcpy(&count, content.data(), sizeof count);
    content.remove_prefix(sizeof count);

    content.remove_prefix(std::min(content.find('\0'), content.size()));
    content.remove_prefix(std::min(content.find_first_not_of('\0'), content.size()));

    std::size_t end = 0;
    for (int i = 0; i < count && end < content.size(); ++i) {
        end = std::min(content.find('\0', end), content.size() - 1) + 1;
    }
    return join_command_line(content.substr(0, end));
}

bool is_core_process(const ProcessInfo& info) {
    if (info.pid <= 1) return true;
    if (!info.name) return false;

    // Another program can have the same name, but not in these folders, which
    // macOS protects.
    if (info.executable) {
        constexpr std::string_view folders[] = {"/sbin/", "/usr/sbin/", "/usr/libexec/",
                                                "/System/"};
        if (std::none_of(std::begin(folders), std::end(folders), [&](std::string_view folder) {
                return info.executable.value().starts_with(folder);
            })) {
            return false;
        }
    }
    constexpr std::string_view names[] = {
        "WindowServer",    "configd",         "coreservicesd", "diskarbitrationd",
        "kernelmanagerd",  "launchservicesd", "logd",          "loginwindow",
        "mDNSResponder",   "notifyd",         "opendirectoryd", "powerd",
        "securityd",       "syspolicyd",      "tccd",          "trustd",
        "watchdogd",
    };
    return std::find(std::begin(names), std::end(names), info.name.value()) != std::end(names);
}

}  // namespace portformance::macos
