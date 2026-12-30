#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include <cstdio>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "cli/app.hpp"
#include "cli/exit_code.hpp"
#include "platform/platform.hpp"

namespace {

bool is_terminal(std::FILE* file) {
#ifdef _WIN32
    return _isatty(_fileno(file)) != 0;
#else
    return isatty(fileno(file)) != 0;
#endif
}

}  // namespace

int main(int argc, char** argv) {
    try {
        // Questions are only useful when the user can see and answer them.
        portformance::cli::Terminal terminal;
        if (is_terminal(stdin) && is_terminal(stdout)) terminal.input = &std::cin;

        const auto platform = portformance::make_platform();
        return portformance::cli::run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc),
                                      platform.get(), std::cout, std::cerr, terminal);
    } catch (const std::exception& error) {
        std::cerr << "portformance: " << error.what() << '\n';
        return portformance::cli::kFailure;
    }
}
