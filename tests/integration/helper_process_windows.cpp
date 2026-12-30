#include <windows.h>

#include <cstdlib>
#include <stdexcept>

#include "helper_process.hpp"

namespace portformance::testing {

HelperProcess::HelperProcess(std::vector<std::string> args) {
    std::string command = "\"" PORT_HELPER_PATH "\"";
    for (const auto& arg : args) command += " " + arg;
    command_line_ = command;

    // The helper inherits only its own two ends of the pipes.
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE input_read, input_write, output_read, output_write;
    if (!CreatePipe(&input_read, &input_write, &inherit, 0) ||
        !CreatePipe(&output_read, &output_write, &inherit, 0)) {
        throw std::runtime_error("CreatePipe failed");
    }
    SetHandleInformation(input_write, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(output_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input_read;
    startup.hStdOutput = output_write;
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessA(nullptr, command.data(), nullptr, nullptr, TRUE, 0,
                                        nullptr, nullptr, &startup, &process);
    CloseHandle(input_read);
    CloseHandle(output_write);
    input_ = input_write;
    if (started) {
        CloseHandle(process.hThread);
        process_ = process.hProcess;
        pid_ = process.dwProcessId;
    } else {
        reaped_ = true;
    }

    std::string text;
    char next;
    DWORD read = 0;
    while (started && ReadFile(output_read, &next, 1, &read, nullptr) && read == 1 &&
           next != '\n') {
        text += next;
    }
    CloseHandle(output_read);
    port_ = static_cast<std::uint16_t>(std::atoi(text.c_str()));
    if (port_ == 0) {
        stop();
        throw std::runtime_error("port_helper did not open its port");
    }
}

HelperProcess::~HelperProcess() { stop(); }

void HelperProcess::stop() {
    if (input_) CloseHandle(input_);
    input_ = nullptr;
    if (process_) {
        WaitForSingleObject(process_, INFINITE);
        CloseHandle(process_);
    }
    process_ = nullptr;
    reaped_ = true;
}

bool HelperProcess::is_running() {
    return process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT;
}

}  // namespace portformance::testing
