#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace portformance {

using Pid = std::uint32_t;

enum class Protocol { Tcp, Udp };

// Why the operating system did not give us a value. These are normal answers
// that the interface must display, so they are returned and never thrown.
enum class Problem {
    PermissionDenied,
    Unavailable,
    ProcessExited,
};

std::string_view to_string(Protocol protocol);
std::string_view to_string(Problem problem);

// Either a value or the reason it is missing.
template <typename T>
class Result {
public:
    Result(T value) : data_(std::in_place_index<0>, std::move(value)) {}
    Result(Problem problem) : data_(std::in_place_index<1>, problem) {}

    bool ok() const { return data_.index() == 0; }
    explicit operator bool() const { return ok(); }

    // Calling the wrong accessor throws std::bad_variant_access.
    const T& value() const { return std::get<0>(data_); }
    Problem problem() const { return std::get<1>(data_); }

    friend bool operator==(const Result&, const Result&) = default;

private:
    std::variant<T, Problem> data_;
};

// A listening TCP port or a bound UDP port, as the operating system reports it.
struct Socket {
    Protocol protocol;
    std::string address;
    std::uint16_t port;
    // A socket can be shared by several processes, for example after a fork.
    Result<std::vector<Pid>> owners;
};

struct StartTime {
    // The operating system's own start value, unrounded. Together with the PID
    // it identifies a process, so a reused PID can be detected.
    std::uint64_t id;
    // The same moment as a clock time, for display only.
    std::chrono::system_clock::time_point time;

    friend bool operator==(const StartTime& a, const StartTime& b) { return a.id == b.id; }
};

struct ProcessInfo {
    Pid pid;
    Result<std::string> name;
    Result<std::string> executable;
    Result<std::string> command_line;
    Result<Pid> parent_pid;
    Result<std::string> working_directory;
    Result<StartTime> start_time;
};

enum class StopMethod {
    // Asks the process to exit, which it can ignore.
    Polite,
    // Ends the process at once, so it cannot save its work.
    Force,
};

// One line of the port list: a socket matched to one of its owners.
struct PortEntry {
    Protocol protocol;
    std::string address;
    std::uint16_t port;
    Result<Pid> pid;
    Result<std::string> process_name;

    friend bool operator==(const PortEntry&, const PortEntry&) = default;
};

// Every field that is set must match.
struct PortFilter {
    std::optional<std::uint16_t> port;
    std::optional<Pid> pid;
    // Matches any part of the process name, ignoring ASCII case.
    std::optional<std::string> name;
    std::optional<Protocol> protocol;
};

}  // namespace portformance
