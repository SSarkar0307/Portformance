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
#include "cli/stop_process.hpp"
#include "core/processes.hpp"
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

        const auto confirm_stop = [this](const std::string& question) { return confirm(question); };
        return stop_process(platform_, {pid, options_.port, options_.force},
                            {out_, err_, confirm_stop, terminal_.sleep, options_.yes});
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
            print_unknown_owner(entry, err_);
            denied = denied || entry.pid.problem() == Problem::PermissionDenied;
        }
        if (denied) err_ << kUnknownOwnerHint;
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

    bool confirm(const std::string& question) {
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
