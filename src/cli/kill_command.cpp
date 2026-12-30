#include "cli/kill_command.hpp"

#include <algorithm>
#include <charconv>
#include <istream>
#include <ostream>
#include <set>
#include <string>
#include <vector>

#include "cli/details.hpp"
#include "cli/exit_code.hpp"
#include "cli/text.hpp"
#include "core/processes.hpp"
#include "core/stop.hpp"
#include "core/text.hpp"

namespace portformance::cli {
namespace {

class KillCommand {
public:
    KillCommand(Platform& platform, const KillOptions& options, const Terminal& terminal,
                std::ostream& out, std::ostream& err)
        : platform_(platform), options_(options), terminal_(terminal), out_(out), err_(err) {}

    int run() {
        if (!options_.yes && !terminal_.input) {
            err_ << "portformance: kill needs a terminal to ask for confirmation. Use --yes to "
                    "stop without asking.\n";
            return kWrongUsage;
        }
        if (options_.yes && !options_.force && !platform_.can_stop_politely()) {
            err_ << "portformance: this system can only force a stop, so --yes also needs "
                    "--force.\n";
            return kWrongUsage;
        }

        Pid pid = 0;
        if (options_.pid) {
            pid = *options_.pid;
        } else if (const auto code = choose_process(pid)) {
            return *code;
        }

        const auto prepared = prepare_stop(platform_, pid, options_.port);
        if (const auto* refusal = std::get_if<StopRefusal>(&prepared)) return refuse(pid, *refusal);
        return stop(std::get<StopPlan>(prepared));
    }

private:
    // Sets `pid`, or returns the exit code when there is nothing to stop.
    std::optional<int> choose_process(Pid& pid) {
        const auto port = *options_.port;
        const auto result = inspect_port(platform_, port);
        if (!result) {
            err_ << "portformance: could not list ports: " << to_string(result.problem()) << '\n';
            return result.problem() == Problem::PermissionDenied ? kPermissionDenied : kFailure;
        }
        const auto& [owners, unknown_owners] = result.value();
        if (result.value().port_is_free()) {
            err_ << "Nothing is using port " << port << ".\n";
            return kNothingOnPort;
        }

        bool denied = false;
        for (const auto& entry : unknown_owners) {
            err_ << show_endpoint(entry) << " is in use, but its process is not known: "
                 << to_string(entry.pid.problem()) << '\n';
            denied = denied || entry.pid.problem() == Problem::PermissionDenied;
        }
        if (denied) print_permission_hint();
        if (owners.empty()) return denied ? kPermissionDenied : kFailure;
        if (owners.size() == 1) {
            pid = owners.front().pid;
            return std::nullopt;
        }

        // Without a choice from the user, any of them could be the wrong one.
        const bool can_ask = !options_.yes;
        auto& list = can_ask ? out_ : err_;
        list << owners.size() << " processes are using port " << port << ":\n";
        std::set<Pid> choices;
        for (const auto& owner : owners) {
            choices.insert(owner.pid);
            list << "  " << owner.pid << "  ";
            if (owner.details) {
                const auto& info = owner.details.value().info;
                list << show(info.name) << "  " << show(info.command_line) << '\n';
            } else {
                list << to_string(owner.details.problem()) << '\n';
            }
        }
        if (!can_ask) {
            err_ << "Choose one with --pid.\n";
            return kWrongUsage;
        }
        return ask_for_pid(choices, pid);
    }

    std::optional<int> ask_for_pid(const std::set<Pid>& choices, Pid& pid) {
        while (true) {
            const auto answer = ask("Which PID should be stopped? (Enter to cancel) ");
            if (answer.empty()) return cancelled();
            Pid chosen = 0;
            const auto [end, error] =
                std::from_chars(answer.data(), answer.data() + answer.size(), chosen);
            if (error == std::errc{} && end == answer.data() + answer.size() &&
                choices.count(chosen) != 0) {
                pid = chosen;
                return std::nullopt;
            }
            out_ << "That PID is not in the list.\n";
        }
    }

    int stop(const StopPlan& plan) {
        const std::string target = describe(plan);
        print_details(plan.process(), out_);
        out_ << '\n';
        if (plan.owned_by_docker()) {
            out_ << "Warning: this process belongs to Docker. Stopping it may affect other "
                    "containers.\nTo free the port, stop the container that uses it instead.\n\n";
        }

        const bool force = options_.force || plan.force_only();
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
        bool exited = wait_for_exit(platform_, plan, kExitTimeout, terminal_.sleep);

        if (!exited && !force) {
            if (options_.yes) {
                err_ << target << " is still running. To force it to stop, use --force --yes.\n";
                return kFailure;
            }
            out_ << target << " is still running.\n";
            if (!confirm_force(target)) {
                out_ << "It was not forced to stop, and may still exit later.\n";
                return kFailure;
            }
            if (const auto code = send(plan, StopMethod::Force)) return *code;
            exited = wait_for_exit(platform_, plan, kExitTimeout, terminal_.sleep);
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
        const auto in_use = ports_still_in_use(platform_, plan, terminal_.sleep);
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
        if (options_.yes) return true;
        const auto answer = to_lower(ask(question + " [y/N] "));
        return answer == "y" || answer == "yes";
    }

    // Empty at the end of the input.
    std::string ask(const std::string& question) {
        out_ << question << std::flush;
        std::string answer;
        if (!std::getline(*terminal_.input, answer)) {
            out_ << '\n';
            return {};
        }
        const auto first = answer.find_first_not_of(" \t\r");
        if (first == std::string::npos) return {};
        return answer.substr(first, answer.find_last_not_of(" \t\r") - first + 1);
    }

    int cancelled() {
        out_ << "Cancelled. Nothing was stopped.\n";
        return kFailure;
    }

    void print_permission_hint() {
        err_ << "Running with higher permissions may show the process.\n";
    }

    static std::string describe(const StopPlan& plan) {
        return "PID " + std::to_string(plan.pid()) + " (" + show(plan.process().info.name) + ")";
    }

    Platform& platform_;
    const KillOptions& options_;
    const Terminal& terminal_;
    std::ostream& out_;
    std::ostream& err_;
};

}  // namespace

int run_kill(Platform& platform, const KillOptions& options, const Terminal& terminal,
             std::ostream& out, std::ostream& err) {
    return KillCommand(platform, options, terminal, out, err).run();
}

}  // namespace portformance::cli
