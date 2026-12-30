#include "core/stop.hpp"

#include <algorithm>
#include <string>
#include <thread>

#include "core/ports.hpp"
#include "core/text.hpp"

namespace portformance {
namespace {

constexpr std::chrono::milliseconds kPollInterval{50};
constexpr std::chrono::milliseconds kRestartDelay{500};

bool is_docker_name(std::string_view text) {
    const std::string name = to_lower(text.substr(text.find_last_of("/\\") + 1));
    constexpr std::string_view prefixes[] = {"docker-proxy", "dockerd",     "docker desktop",
                                             "com.docker.",  "containerd",  "rootlesskit",
                                             "vpnkit"};
    return std::any_of(std::begin(prefixes), std::end(prefixes),
                       [&](std::string_view prefix) { return name.starts_with(prefix); });
}

bool is_docker(const ProcessInfo& info) {
    return (info.name && is_docker_name(info.name.value())) ||
           (info.executable && is_docker_name(info.executable.value()));
}

StopRefusal refusal_from(Problem problem) {
    switch (problem) {
        case Problem::ProcessExited: return StopRefusal::NotRunning;
        case Problem::PermissionDenied: return StopRefusal::PermissionDenied;
        case Problem::Unavailable: break;
    }
    return StopRefusal::CannotIdentify;
}

StopRequest request_from(Problem problem) {
    switch (problem) {
        case Problem::ProcessExited: return StopRequest::AlreadyExited;
        case Problem::PermissionDenied: return StopRequest::PermissionDenied;
        case Problem::Unavailable: break;
    }
    return StopRequest::Failed;
}

bool has_exited(Platform& platform, const StopPlan& plan) {
    const auto process = platform.open_process(plan.pid());
    if (!process) return process.problem() == Problem::ProcessExited;
    const auto start = process.value()->start_time();
    if (!start) return start.problem() == Problem::ProcessExited;
    // A different start time means that the PID was reused after the exit.
    return start.value() != plan.start_time();
}

}  // namespace

std::string_view to_string(StopRefusal refusal) {
    switch (refusal) {
        case StopRefusal::Itself: return "this is Portformance itself";
        case StopRefusal::SystemProcess: return "this is a core system process";
        case StopRefusal::NotRunning: return "the process is not running";
        case StopRefusal::PermissionDenied: return "permission denied";
        case StopRefusal::CannotIdentify: return "the process could not be identified safely";
    }
    return "unknown";
}

PrepareResult prepare_stop(Platform& platform, Pid pid, std::optional<std::uint16_t> port) {
    if (pid == platform.own_pid()) return StopRefusal::Itself;
    // PID 0 is never an ordinary process on any system.
    if (pid == 0) return StopRefusal::SystemProcess;

    auto details = inspect_process(platform, pid);
    if (!details) return refusal_from(details.problem());

    const auto& info = details.value().info;
    if (platform.is_system_process(info)) return StopRefusal::SystemProcess;
    if (!info.start_time) return refusal_from(info.start_time.problem());

    StopPlan plan(details.value());
    plan.force_only_ = !platform.can_stop_politely();
    plan.owned_by_docker_ = is_docker(info);
    plan.ports_ = details.value().ports;
    if (plan.ports_ && port) {
        std::vector<PortEntry> wanted = plan.ports_.value();
        std::erase_if(wanted, [&](const PortEntry& entry) { return entry.port != *port; });
        plan.ports_ = std::move(wanted);
    }
    return plan;
}

StopRequest request_stop(Platform& platform, const StopPlan& plan, StopMethod method) {
    if (method == StopMethod::Polite && plan.force_only()) return StopRequest::NeedsForce;

    // Open first and check second, so that the check and the stop both apply to
    // the process that was opened.
    const auto process = platform.open_process(plan.pid());
    if (!process) return request_from(process.problem());

    const auto start = process.value()->start_time();
    if (!start) return request_from(start.problem());
    if (start.value() != plan.start_time()) return StopRequest::ProcessChanged;

    const auto problem = process.value()->stop(method);
    return problem ? request_from(*problem) : StopRequest::Sent;
}

void real_sleep(std::chrono::milliseconds duration) { std::this_thread::sleep_for(duration); }

bool wait_for_exit(Platform& platform, const StopPlan& plan, std::chrono::milliseconds timeout,
                   const Sleep& sleep) {
    for (std::chrono::milliseconds waited{0};; waited += kPollInterval) {
        if (has_exited(platform, plan)) return true;
        if (waited >= timeout) return false;
        sleep(kPollInterval);
    }
}

Result<std::vector<PortEntry>> ports_still_in_use(Platform& platform, const StopPlan& plan,
                                                  const Sleep& sleep) {
    if (!plan.ports()) return plan.ports().problem();
    const auto& ports = plan.ports().value();
    if (ports.empty()) return std::vector<PortEntry>{};
    sleep(kRestartDelay);

    const auto current = list_ports(platform);
    if (!current) return current.problem();

    std::vector<PortEntry> in_use;
    for (const auto& entry : current.value()) {
        const bool wanted =
            std::any_of(ports.begin(), ports.end(), [&](const PortEntry& port) {
                return port.port == entry.port && port.protocol == entry.protocol;
            });
        if (wanted) in_use.push_back(entry);
    }
    return in_use;
}

}  // namespace portformance
