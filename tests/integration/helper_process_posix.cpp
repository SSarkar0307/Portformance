#include "helper_process.hpp"

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <stdexcept>

namespace portformance::testing {
namespace {

// Close-on-exec keeps one helper from holding another's input open. macOS has
// no pipe2() to do this in one step.
bool open_pipe(int (&ends)[2]) {
    if (pipe(ends) != 0) return false;
    for (const int end : ends) fcntl(end, F_SETFD, FD_CLOEXEC);
    return true;
}

}  // namespace

HelperProcess::HelperProcess(std::vector<std::string> args) {
    args.insert(args.begin(), PORT_HELPER_PATH);
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    for (const auto& arg : args) command_line_ += (command_line_.empty() ? "" : " ") + arg;

    int input[2], output[2];
    if (!open_pipe(input)) throw std::runtime_error("pipe failed");
    if (!open_pipe(output)) {
        close(input[0]);
        close(input[1]);
        throw std::runtime_error("pipe failed");
    }

    const pid_t child = fork();
    if (child == 0) {
        dup2(input[0], STDIN_FILENO);
        dup2(output[1], STDOUT_FILENO);
        execv(argv[0], argv.data());
        _exit(127);
    }
    close(input[0]);
    close(output[1]);
    input_ = input[1];
    if (child > 0) pid_ = static_cast<Pid>(child);

    std::string text;
    char byte;
    while (child > 0 && read(output[0], &byte, 1) == 1 && byte != '\n') text += byte;
    close(output[0]);
    port_ = static_cast<std::uint16_t>(std::atoi(text.c_str()));
    if (port_ == 0) {
        stop();
        throw std::runtime_error("port_helper did not open its port");
    }
}

HelperProcess::~HelperProcess() { stop(); }

void HelperProcess::stop() {
    if (input_ >= 0) close(input_);
    input_ = -1;
    if (pid_ != 0 && !reaped_) waitpid(static_cast<pid_t>(pid_), nullptr, 0);
    reaped_ = true;
}

bool HelperProcess::is_running() {
    if (!reaped_) reaped_ = waitpid(static_cast<pid_t>(pid_), nullptr, WNOHANG) != 0;
    return !reaped_;
}

}  // namespace portformance::testing
