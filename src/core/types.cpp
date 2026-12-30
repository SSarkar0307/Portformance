#include "core/types.hpp"

namespace portformance {

std::string_view to_string(Protocol protocol) {
    switch (protocol) {
        case Protocol::Tcp: return "TCP";
        case Protocol::Udp: return "UDP";
    }
    return "unknown";
}

std::string_view to_string(Problem problem) {
    switch (problem) {
        case Problem::PermissionDenied: return "permission denied";
        case Problem::Unavailable: return "unavailable";
        case Problem::ProcessExited: return "process has exited";
    }
    return "unknown";
}

}  // namespace portformance
