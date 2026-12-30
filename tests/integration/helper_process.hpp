#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace portformance::testing {

// Runs port_helper while this object exists. Tests only ever touch processes
// that they started this way.
class HelperProcess {
public:
    // Returns once the port is open. Throws std::runtime_error if it cannot be.
    explicit HelperProcess(std::vector<std::string> args);
    ~HelperProcess();
    HelperProcess(const HelperProcess&) = delete;
    HelperProcess& operator=(const HelperProcess&) = delete;

    Pid pid() const { return pid_; }
    std::uint16_t port() const { return port_; }

    // Ends the process and waits until it is gone.
    void stop();

private:
    Pid pid_ = 0;
    std::uint16_t port_ = 0;
    int input_ = -1;
};

}  // namespace portformance::testing
