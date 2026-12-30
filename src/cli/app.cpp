#include "cli/app.hpp"

#include <algorithm>
#include <ostream>

#include <CLI/CLI.hpp>

#include "cli/exit_code.hpp"

namespace portformance::cli {

int run(std::vector<std::string> args, std::ostream& out, std::ostream& err) {
    CLI::App app{"Shows which process is using a port, explains what it is, and stops it safely.",
                 "portformance"};
    app.set_version_flag("--version", "portformance " PORTFORMANCE_VERSION);

    try {
        // CLI11 takes its arguments in reverse order.
        std::reverse(args.begin(), args.end());
        app.parse(std::move(args));
    } catch (const CLI::ParseError& error) {
        // --help and --version also arrive here, with a code of 0.
        return app.exit(error, out, err) == 0 ? kSuccess : kWrongUsage;
    }

    out << app.help();
    return kSuccess;
}

}  // namespace portformance::cli
