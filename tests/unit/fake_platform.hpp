#pragma once

#include <map>
#include <string>
#include <vector>

#include "platform/platform.hpp"

namespace portformance::testing {

// A pretend operating system. Tests fill in the sockets and processes.
class FakePlatform : public Platform {
public:
    Result<std::vector<Socket>> sockets = std::vector<Socket>{};
    std::map<Pid, ProcessInfo> processes;
    int name_lookups = 0;

    void add_process(Pid pid, std::string name) {
        processes.insert_or_assign(
            pid, ProcessInfo{pid, std::move(name), Problem::Unavailable, Problem::Unavailable,
                             Problem::Unavailable, Problem::Unavailable, Problem::Unavailable});
    }

    Result<std::vector<Socket>> list_sockets() override { return sockets; }

    Result<std::string> process_name(Pid pid) override {
        ++name_lookups;
        const auto info = process_info(pid);
        return info ? info.value().name : Result<std::string>(info.problem());
    }

    Result<ProcessInfo> process_info(Pid pid) override {
        const auto found = processes.find(pid);
        if (found == processes.end()) return Problem::ProcessExited;
        return found->second;
    }
};

}  // namespace portformance::testing
