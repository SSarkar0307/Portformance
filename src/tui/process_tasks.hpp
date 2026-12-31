#pragma once

#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/types.hpp"
#include "platform/platform.hpp"

namespace portformance::tui {

class Dashboard;

// Inspects and stops processes for the dashboard. That can take seconds, so it
// happens on another thread. One task runs at a time.
class ProcessTasks {
public:
    using Change = std::function<void(Dashboard&)>;

    // `post` runs a change on the dashboard's own thread. `fail` gets an error
    // that ended a task. Both are called from the other thread.
    ProcessTasks(Platform& platform, std::function<void(Change)> post,
                 std::function<void(std::exception_ptr)> fail);
    // Answers an open question with no, and does not wait for a process to exit.
    ~ProcessTasks();
    ProcessTasks(const ProcessTasks&) = delete;
    ProcessTasks& operator=(const ProcessTasks&) = delete;

    void inspect(PortEntry entry);
    void stop(PortEntry entry);
    // Answers the question that the dashboard shows.
    void answer(bool yes);

private:
    void start(std::function<void(std::ostream&)> task);
    void run_inspect(const PortEntry& entry, std::ostream& out);
    void run_stop(const PortEntry& entry, std::ostream& out);
    bool confirm(const std::string& question);
    void sleep(std::chrono::milliseconds duration);

    Platform& platform_;
    std::function<void(Change)> post_;
    std::function<void(std::exception_ptr)> fail_;

    std::mutex mutex_;
    std::condition_variable changed_;
    // Protected by mutex_.
    bool closing_ = false;
    std::optional<bool> answer_;

    std::thread thread_;
};

}  // namespace portformance::tui
