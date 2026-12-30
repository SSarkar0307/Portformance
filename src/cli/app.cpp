#include "cli/app.hpp"

#include <algorithm>
#include <map>
#include <ostream>

#include <CLI/CLI.hpp>

#include "cli/exit_code.hpp"
#include "cli/ports_command.hpp"

namespace portformance::cli {

int run(std::vector<std::string> args, Platform* platform, std::ostream& out, std::ostream& err) {
    CLI::App app{"Shows which process is using a port, explains what it is, and stops it safely.",
                 "portformance"};
    app.set_version_flag("--version", "portformance " PORTFORMANCE_VERSION);
    app.require_subcommand(0, 1);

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

    try {
        // CLI11 takes its arguments in reverse order.
        std::reverse(args.begin(), args.end());
        app.parse(std::move(args));
    } catch (const CLI::ParseError& error) {
        // --help and --version also arrive here, with a code of 0.
        return app.exit(error, out, err) == 0 ? kSuccess : kWrongUsage;
    }

    if (app.get_subcommands().empty()) {
        out << app.help();
        return kSuccess;
    }
    if (!platform) {
        err << "portformance: this operating system is not supported yet\n";
        return kFailure;
    }
    return run_ports(*platform, filter, json, out, err);
}

}  // namespace portformance::cli
