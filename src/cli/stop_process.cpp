#include "cli/stop_process.hpp"

#include <ostream>
#include <set>
#include <variant>

#include "cli/details.hpp"
#include "cli/exit_code.hpp"
#include "cli/text.hpp"

namespace portformance::cli {
namespace {

class StopProcess {
public:
    StopProcess(Platform& platform, const StopTarget& target, const StopDialog& dialog)
        : platform_(platform), target_(target), dialog_(dialog), out_(dialog.out),
          err_(dialog.err) {}

    int run() {
        const auto prepared = prepare_stop(platform_, target_.pid, target_.port);
        if (const auto* refusal = std::get_if<StopRefusal>(&prepared)) {
            return refuse(target_.pid, *refusal);
        }
        const auto& plan = std::get<StopPlan>(prepared);
        // The port was looked up a moment ago, so its process may have changed.
        if (target_.port && plan.ports() && plan.ports().value().empty()) {
            err_ << describe(plan) << " no longer uses port " << *target_.port
                 << ", so nothing was stopped.\n";
            return kFailure;
        }
        return stop(plan);
    }

private:
    int stop(const StopPlan& plan) {
        const std::string target = describe(plan);
        print_details(plan.process(), out_);
        out_ << '\n';
        if (plan.owned_by_docker()) {
            out_ << "Warning: this process belongs to Docker. Stopping it may affect other "
                    "containers.\nTo free the port, stop the container that uses it instead.\n\n";
        }

        const bool force = target_.force || plan.force_only();
        if (force) {
            if (plan.force_only()) {
                out_ << "This system has no general way to ask a program to exit, so the stop is "
                        "forced.\n";
            }
            if (!confirm_force(target)) return cancelled();
        } else if (!confirm("Stop " + target + "?")) {
            return cancelled();
        }

        if (const auto code = send(plan, force ? StopMethod::Force : StopMethod::Polite)) {
            return *code;
        }
        if (!force) {
            out_ << "Asked " << target << " to exit. Waiting up to " << kExitTimeout.count()
                 << " seconds.\n"
                 << std::flush;
        }
        bool exited = wait_for_exit(platform_, plan, kExitTimeout, dialog_.sleep);

        if (!exited && !force) {
            if (dialog_.agreed) {
                err_ << target << " is still running. To force it to stop, use --force --yes.\n";
                return kFailure;
            }
            out_ << target << " is still running.\n";
            if (!confirm_force(target)) {
                out_ << "It was not forced to stop, and may still exit later.\n";
                return kFailure;
            }
            if (const auto code = send(plan, StopMethod::Force)) return *code;
            exited = wait_for_exit(platform_, plan, kExitTimeout, dialog_.sleep);
        }
        if (!exited) {
            err_ << target << " is still running, even after a forced stop.\n";
            return kFailure;
        }
        out_ << "Stopped " << target << ".\n";
        return report_ports(plan);
    }

    // Returns the exit code when the process was not reached. A process that
    // has just exited counts as reached, because the result is the same.
    std::optional<int> send(const StopPlan& plan, StopMethod method) {
        const std::string target = describe(plan);
        switch (request_stop(platform_, plan, method)) {
            case StopRequest::Sent:
            case StopRequest::AlreadyExited: return std::nullopt;
            case StopRequest::ProcessChanged:
                err_ << "Cancelled. PID " << plan.pid()
                     << " now belongs to another process, so nothing was stopped.\n";
                return kFailure;
            case StopRequest::PermissionDenied:
                err_ << "portformance: could not stop " << target
                     << ": permission denied. Try again with higher permissions.\n";
                return kPermissionDenied;
            case StopRequest::NeedsForce:
            case StopRequest::Failed: break;
        }
        err_ << "portformance: could not stop " << target << ".\n";
        return kFailure;
    }

    int report_ports(const StopPlan& plan) {
        const auto in_use = ports_still_in_use(platform_, plan, dialog_.sleep);
        if (!in_use) {
            err_ << "Could not check whether its ports are free: " << to_string(in_use.problem())
                 << '\n';
            return kFailure;
        }
        if (in_use.value().empty()) {
            std::set<std::uint16_t> ports;
            for (const auto& entry : plan.ports().value()) ports.insert(entry.port);
            for (const auto port : ports) out_ << "Port " << port << " is free.\n";
            return kSuccess;
        }
        for (const auto& entry : in_use.value()) {
            err_ << show_endpoint(entry) << " is still in use by ";
            if (entry.pid) {
                err_ << "PID " << entry.pid.value() << " (" << show(entry.process_name) << ").\n";
            } else {
                err_ << "an unknown process: " << to_string(entry.pid.problem()) << ".\n";
            }
        }
        err_ << "Another process may share the port, or a tool may have restarted this one.\n";
        return kFailure;
    }

    int refuse(Pid pid, StopRefusal refusal) {
        if (refusal == StopRefusal::NotRunning) {
            err_ << "There is no process with PID " << pid << ".\n";
            return kFailure;
        }
        const auto name = platform_.process_name(pid);
        err_ << "Refusing to stop PID " << pid;
        if (name) err_ << " (" << printable(name.value()) << ")";
        err_ << ": " << to_string(refusal) << ".\n";
        return refusal == StopRefusal::PermissionDenied ? kPermissionDenied : kFailure;
    }

    bool confirm_force(const std::string& target) {
        out_ << "A forced stop ends the process at once, so it cannot save its work.\n";
        return confirm("Force " + target + " to stop?");
    }

    bool confirm(const std::string& question) {
        return dialog_.agreed || (dialog_.confirm && dialog_.confirm(question));
    }

    int cancelled() {
        out_ << "Cancelled. Nothing was stopped.\n";
        return kFailure;
    }

    static std::string describe(const StopPlan& plan) {
        return "PID " + std::to_string(plan.pid()) + " (" + show(plan.process().info.name) + ")";
    }

    Platform& platform_;
    const StopTarget& target_;
    const StopDialog& dialog_;
    std::ostream& out_;
    std::ostream& err_;
};

}  // namespace

int stop_process(Platform& platform, const StopTarget& target, const StopDialog& dialog) {
    return StopProcess(platform, target, dialog).run();
}

}  // namespace portformance::cli
