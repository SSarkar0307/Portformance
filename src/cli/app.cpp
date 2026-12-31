#include "cli/app.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <ostream>

#include <CLI/CLI.hpp>

#include "cli/exit_code.hpp"
#include "cli/inspect_command.hpp"
#include "cli/kill_command.hpp"
#include "cli/ports_command.hpp"

namespace portformance::cli {

int run(std::vector<std::string> args, Platform* platform, std::ostream& out, std::ostream& err,
        const Terminal& terminal) {
    CLI::App app{"Shows which process is using a port, explains what it is, and stops it safely.",
                 "portformance"};
    app.set_version_flag("--version", "portformance " PORTFORMANCE_VERSION);
    app.require_subcommand(0, 1);
    app.footer("Without a command, opens the live dashboard.");

    PortFilter filter;
    bool json = false;
    auto* ports = app.add_subcommand("ports", "List ports in use");
    ports->add_option("--port", filter.port, "Only this port")->check(CLI::Range(1, 65535));
    ports->add_option("--pid", filter.pid, "Only this process ID");
    ports->add_option("--name", filter.name, "Only process names containing this text");
    ports->add_option("--protocol", filter.protocol, "Only tcp or udp")
        ->transform(CLI::CheckedTransformer(
            std::map<std::string, Protocol>{{"tcp", Protocol::Tcp}, {"udp", Protocol::Udp}},
            CLI::ignore_case))
        ->type_name("tcp|udp");
    ports->add_flag("--json", json, "Print JSON");

    std::optional<std::uint16_t> target_port;
    std::optional<Pid> target_pid;
    auto* inspect = app.add_subcommand("inspect", "Show the process using a port");
    auto* target = inspect->add_option_group("Target", "Give a port or a process ID");
    target->add_option("port", target_port, "The port to look up")->check(CLI::Range(1, 65535));
    target->add_option("--pid", target_pid, "A process ID instead of a port");
    target->require_option(1);
    inspect->add_flag("--json", json, "Print JSON");

    KillOptions kill_options;
    auto* kill = app.add_subcommand("kill", "Stop the process using a port");
    auto* kill_target = kill->add_option_group("Target", "Give a port or a process ID");
    kill_target->add_option("port", kill_options.port, "The port to free")
        ->check(CLI::Range(1, 65535));
    kill_target->add_option("--pid", kill_options.pid, "A process ID instead of a port");
    kill_target->require_option(1);
    kill->add_flag("--force", kill_options.force, "End the process at once, without asking it to exit");
    kill->add_flag("--yes", kill_options.yes, "Skip the confirmation");

    try {
        // CLI11 takes its arguments in reverse order.
        std::reverse(args.begin(), args.end());
        app.parse(std::move(args));
    } catch (const CLI::ParseError& error) {
        // --help and --version also arrive here, with a code of 0.
        return app.exit(error, out, err) == 0 ? kSuccess : kWrongUsage;
    }

    if (!platform) {
        err << "portformance: this operating system is not supported yet\n";
        return kFailure;
    }
    if (app.get_subcommands().empty()) {
        if (terminal.dashboard) return terminal.dashboard(*platform);
        err << "portformance: the dashboard needs a terminal. Use 'portformance ports' in "
               "scripts, or see --help.\n";
        return kWrongUsage;
    }
    if (kill->parsed()) return run_kill(*platform, kill_options, terminal, out, err);
    if (inspect->parsed()) {
        return target_port ? run_inspect_port(*platform, *target_port, json, out, err)
                           : run_inspect_pid(*platform, *target_pid, json, out, err);
    }
    return run_ports(*platform, filter, json, out, err);
}

}  // namespace portformance::cli
