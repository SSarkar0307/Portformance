#include "tui/run_dashboard.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

#include <chrono>
#include <condition_variable>
#include <csignal>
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

#ifdef _WIN32

// Quits the normal way on Ctrl+C and Ctrl+Break, so that the console is
// restored. Windows would otherwise end the program at once.
class ConsoleInterrupts {
public:
    ConsoleInterrupts() {
        // The library gets a Ctrl+C that comes while it starts. After restoring the
        // console, it passes that on to this, which lets the program end normally.
        std::signal(SIGINT, [](int) {});
        SetConsoleCtrlHandler(on_interrupt, TRUE);
        // Makes Ctrl+C a key like any other.
        has_mode_ = GetConsoleMode(input_, &mode_) != 0;
        if (has_mode_) SetConsoleMode(input_, mode_ & ~DWORD{ENABLE_PROCESSED_INPUT});
    }
    ~ConsoleInterrupts() {
        SetConsoleCtrlHandler(on_interrupt, FALSE);
        std::signal(SIGINT, SIG_DFL);
        if (has_mode_) SetConsoleMode(input_, mode_);
    }
    ConsoleInterrupts(const ConsoleInterrupts&) = delete;
    ConsoleInterrupts& operator=(const ConsoleInterrupts&) = delete;

    // Quits this app from now on, also for an interrupt that came before.
    void attach(ftxui::App& app) {
        {
            const std::lock_guard lock(mutex_);
            app_ = &app;
            if (interrupted_) app.Exit();
        }
        // Windows asks the newest handler first. The library adds its own when it
        // starts, so this one is added again after that.
        app.Post([] {
            SetConsoleCtrlHandler(on_interrupt, FALSE);
            SetConsoleCtrlHandler(on_interrupt, TRUE);
        });
    }
    // Before the app is gone.
    void detach() {
        const std::lock_guard lock(mutex_);
        app_ = nullptr;
    }

private:
    // Windows calls this on a thread of its own.
    static BOOL WINAPI on_interrupt(DWORD event) {
        if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
        const std::lock_guard lock(mutex_);
        interrupted_ = true;
        if (app_) app_->Exit();
        return TRUE;
    }

    static inline std::mutex mutex_;
    static inline ftxui::App* app_ = nullptr;
    static inline bool interrupted_ = false;

    HANDLE input_ = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode_ = 0;
    bool has_mode_ = false;
};

#else

// The library restores the terminal after every signal that asks to quit, and
// then lets the signal end the program as usual.
struct ConsoleInterrupts {
    void attach(ftxui::App&) {}
    void detach() {}
};

#endif

// Connects an app for as long as both exist.
class InterruptScope {
public:
    InterruptScope(ConsoleInterrupts& interrupts, ftxui::App& app) : interrupts_(interrupts) {
        interrupts_.attach(app);
    }
    ~InterruptScope() { interrupts_.detach(); }
    InterruptScope(const InterruptScope&) = delete;
    InterruptScope& operator=(const InterruptScope&) = delete;

private:
    ConsoleInterrupts& interrupts_;
};

}  // namespace

int run_dashboard(Platform& platform) {
    ConsoleInterrupts interrupts;
    auto app = ftxui::App::Fullscreen();
    // Leaves the mouse to the terminal, for selecting and copying text.
    app.TrackMouse(false);
    // The dashboard quits on Ctrl+C like on Q. The library would abort instead.
    app.ForceHandleCtrlC(false);
    const InterruptScope scope(interrupts, app);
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
