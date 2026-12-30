#pragma once

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "platform/platform.hpp"

namespace portformance::testing {

// A pretend operating system. Tests fill in the sockets and processes.
class FakePlatform : public Platform {
public:
    Result<std::vector<Socket>> sockets = std::vector<Socket>{};
    std::map<Pid, ProcessInfo> processes;
    int name_lookups = 0;

    Pid own = 999;
    std::set<Pid> system_processes;
    bool polite = true;
    // Processes that keep running after a polite stop.
    std::set<Pid> stubborn;
    std::optional<Problem> stop_problem;
    // Every stop that reached the system.
    std::vector<std::pair<Pid, StopMethod>> stops;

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

    Pid own_pid() override { return own; }
    bool is_system_process(const ProcessInfo& info) override {
        return system_processes.count(info.pid) != 0;
    }
    bool can_stop_politely() override { return polite; }

    Result<std::unique_ptr<ProcessHandle>> open_process(Pid pid) override {
        if (processes.count(pid) == 0) return Problem::ProcessExited;
        return std::unique_ptr<ProcessHandle>(std::make_unique<Handle>(*this, pid));
    }

    // Ends a process and closes its sockets.
    void remove_process(Pid pid) {
        processes.erase(pid);
        std::vector<Socket> left;
        for (const auto& socket : sockets.value()) {
            if (socket.owners != Result<std::vector<Pid>>(std::vector<Pid>{pid})) {
                left.push_back(socket);
            }
        }
        sockets = left;
    }

private:
    class Handle : public ProcessHandle {
    public:
        Handle(FakePlatform& platform, Pid pid) : platform_(platform), pid_(pid) {}

        Result<StartTime> start_time() override {
            const auto info = platform_.process_info(pid_);
            return info ? info.value().start_time : Result<StartTime>(info.problem());
        }

        std::optional<Problem> stop(StopMethod method) override {
            if (platform_.stop_problem) return platform_.stop_problem;
            platform_.stops.emplace_back(pid_, method);
            if (method == StopMethod::Force || platform_.stubborn.count(pid_) == 0) {
                platform_.remove_process(pid_);
            }
            return {};
        }

    private:
        FakePlatform& platform_;
        Pid pid_;
    };
};

}  // namespace portformance::testing
