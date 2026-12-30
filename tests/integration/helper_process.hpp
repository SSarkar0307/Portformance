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
    const std::string& command_line() const { return command_line_; }

    // False once the process has ended for any reason.
    bool is_running();

    // Ends the process and waits until it is gone.
    void stop();

private:
    Pid pid_ = 0;
    std::uint16_t port_ = 0;
    std::string command_line_;
#ifdef _WIN32
    void* input_ = nullptr;
    void* process_ = nullptr;
#else
    int input_ = -1;
#endif
    // The system may give the PID to another process after this.
    bool reaped_ = false;
};

// Another address of this computer that works without any setup. macOS only has
// 127.0.0.1, so this is the IPv6 one there.
#ifdef __APPLE__
constexpr const char* kSecondAddress = "::1";
#else
constexpr const char* kSecondAddress = "127.0.0.2";
#endif

}  // namespace portformance::testing
