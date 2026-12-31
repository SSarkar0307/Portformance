#include "tui/process_tasks.hpp"

#include <ostream>
#include <sstream>
#include <utility>

#include "cli/details.hpp"
#include "cli/stop_process.hpp"
#include "core/ports.hpp"
#include "core/processes.hpp"
#include "tui/dashboard.hpp"

namespace portformance::tui {
namespace {

// Sends the text to the dashboard whenever the stream is flushed.
class PanelBuffer final : public std::stringbuf {
public:
    explicit PanelBuffer(const std::function<void(ProcessTasks::Change)>& post) : post_(post) {}

private:
    int sync() override {
        post_([text = str()](Dashboard& dashboard) { dashboard.add_text(text); });
        str("");
        return 0;
    }

    const std::function<void(ProcessTasks::Change)>& post_;
};

}  // namespace

ProcessTasks::ProcessTasks(Platform& platform, std::function<void(Change)> post,
                           std::function<void(std::exception_ptr)> fail)
    : platform_(platform), post_(std::move(post)), fail_(std::move(fail)) {}

ProcessTasks::~ProcessTasks() {
    {
        const std::lock_guard lock(mutex_);
        closing_ = true;
    }
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

void ProcessTasks::inspect(PortEntry entry) {
    start([this, entry = std::move(entry)](std::ostream& out) { run_inspect(entry, out); });
}

void ProcessTasks::stop(PortEntry entry) {
    start([this, entry = std::move(entry)](std::ostream& out) { run_stop(entry, out); });
}

void ProcessTasks::answer(bool yes) {
    {
        const std::lock_guard lock(mutex_);
        answer_ = yes;
    }
    changed_.notify_all();
}

void ProcessTasks::start(std::function<void(std::ostream&)> task) {
    // The dashboard waits for the end of a task before it starts another one, so
    // the thread has nothing left to do.
    if (thread_.joinable()) thread_.join();
    thread_ = std::thread([this, task = std::move(task)] {
        try {
            PanelBuffer buffer(post_);
            std::ostream out(&buffer);
            // Otherwise the stream would hide errors from the buffer.
            out.exceptions(std::ios::badbit);
            task(out);
            out.flush();
            post_([](Dashboard& dashboard) { dashboard.finish(); });
        } catch (...) {
            fail_(std::current_exception());
        }
    });
}

void ProcessTasks::run_inspect(const PortEntry& entry, std::ostream& out) {
    if (!entry.pid) {
        cli::print_unknown_owner(entry, out);
        if (entry.pid.problem() == Problem::PermissionDenied) out << cli::kUnknownOwnerHint;
        return;
    }
    const auto details = inspect_process(platform_, entry.pid.value());
    if (details) {
        cli::print_details(details.value(), out);
        if (cli::has_denied_field(details.value())) out << '\n' << cli::kMissingDetailsHint;
    } else if (details.problem() == Problem::ProcessExited) {
        out << "There is no process with PID " << entry.pid.value() << " any more.\n";
    } else {
        out << "Could not inspect PID " << entry.pid.value() << ": "
            << to_string(details.problem()) << ".\n";
    }
}

void ProcessTasks::run_stop(const PortEntry& entry, std::ostream& out) {
    if (!entry.pid) return run_inspect(entry, out);
    cli::stop_process(platform_, {entry.pid.value(), entry.port},
                      {out, out,
                       [&](const std::string& question) {
                           out.flush();
                           return confirm(question);
                       },
                       [this](std::chrono::milliseconds duration) { sleep(duration); }});
    out.flush();
    // Shows the result in the list at once.
    auto ports = list_ports(platform_);
    post_([ports = std::move(ports)](Dashboard& dashboard) { dashboard.show(ports); });
}

bool ProcessTasks::confirm(const std::string& question) {
    {
        const std::lock_guard lock(mutex_);
        answer_.reset();
    }
    post_([question](Dashboard& dashboard) { dashboard.ask(question); });
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return closing_ || answer_; });
    return !closing_ && *answer_;
}

void ProcessTasks::sleep(std::chrono::milliseconds duration) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, duration, [this] { return closing_; });
}

}  // namespace portformance::tui
