#include "tui/run_dashboard.hpp"

#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

#include <ftxui/component/app.hpp>

#include "cli/exit_code.hpp"
#include "core/ports.hpp"
#include "tui/dashboard.hpp"
#include "tui/process_tasks.hpp"

namespace portformance::tui {
namespace {

constexpr std::chrono::seconds kRefreshInterval{2};

// Repeats a task on its own thread, so that slow work never blocks the keys.
class Repeater {
public:
    explicit Repeater(std::function<void()> task)
        : task_(std::move(task)), thread_([this] { run(); }) {}
    ~Repeater() {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        changed_.notify_one();
        thread_.join();
    }
    Repeater(const Repeater&) = delete;
    Repeater& operator=(const Repeater&) = delete;

private:
    void run() {
        std::unique_lock lock(mutex_);
        while (!stopping_) {
            // Counted from the start, so the time the task takes is not added.
            const auto next = std::chrono::steady_clock::now() + kRefreshInterval;
            lock.unlock();
            task_();
            lock.lock();
            changed_.wait_until(lock, next, [this] { return stopping_; });
        }
    }

    std::function<void()> task_;
    std::mutex mutex_;
    std::condition_variable changed_;
    bool stopping_ = false;
    // Last, because it uses everything above.
    std::thread thread_;
};

}  // namespace

int run_dashboard(Platform& platform) {
    auto app = ftxui::App::Fullscreen();
    // Leaves the mouse to the terminal, for selecting and copying text.
    app.TrackMouse(false);
    // The dashboard quits on Ctrl+C like on Q. The library would abort instead.
    app.ForceHandleCtrlC(false);
    // An error on the other thread would end the program without restoring the
    // terminal, so it is passed on to this one.
    std::exception_ptr error;
    const auto fail = [&](std::exception_ptr caught) {
        app.Post([&error, caught] { error = caught; });
        app.Exit();
    };

    std::shared_ptr<Dashboard> dashboard;
    const auto change = [&](ProcessTasks::Change apply) {
        app.Post([&dashboard, apply = std::move(apply)] { apply(*dashboard); });
        // Draws the screen again.
        app.PostEvent(ftxui::Event::Custom);
    };
    {
        ProcessTasks tasks(platform, change, fail);
        dashboard = std::make_shared<Dashboard>(DashboardActions{
            app.ExitLoopClosure(),
            [&](const PortEntry& entry) { tasks.inspect(entry); },
            [&](const PortEntry& entry) { tasks.stop(entry); },
            [&](bool yes) { tasks.answer(yes); },
        });
        const Repeater refresh([&] {
            try {
                auto ports = list_ports(platform);
                change([ports = std::move(ports)](Dashboard& shown) { shown.show(ports); });
            } catch (...) {
                fail(std::current_exception());
            }
        });
        app.Loop(dashboard);
    }
    if (error) std::rethrow_exception(error);
    return cli::kSuccess;
}

}  // namespace portformance::tui
