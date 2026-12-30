#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "cli/app.hpp"
#include "cli/exit_code.hpp"
#include "platform/platform.hpp"

int main(int argc, char** argv) {
    try {
        const auto platform = portformance::make_platform();
        return portformance::cli::run(std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc),
                                      platform.get(), std::cout, std::cerr);
    } catch (const std::exception& error) {
        std::cerr << "portformance: " << error.what() << '\n';
        return portformance::cli::kFailure;
    }
}
