#include "tui/process_tasks.hpp"

#include <chrono>
#include <condition_variable>
#include <exception>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <string>
#include <vector>

#include <ftxui/dom/node.hpp>
#include <ftxui/screen/screen.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fake_platform.hpp"
#include "tui/dashboard.hpp"

namespace portformance::tui {
namespace {

using ftxui::Event;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::Pair;

// Runs the real tasks and the real dashboard on a pretend system.
class ProcessTasksTest : public ::testing::Test {
protected:
    portformance::testing::FakePlatform platform;
    std::unique_ptr<Dashboard> dashboard;
    std::unique_ptr<ProcessTasks> tasks;

    void SetUp() override {
        platform.add_process(10, "node");
        platform.processes.at(10).start_time = StartTime{100, {}};
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 4000, std::vector<Pid>{10}},
            {Protocol::Tcp, "0.0.0.0", 5000, Problem::PermissionDenied},
        };
        tasks = std::make_unique<ProcessTasks>(
            platform, [this](ProcessTasks::Change change) { push(std::move(change)); },
            [](std::exception_ptr caught) { std::rethrow_exception(caught); });
        dashboard = std::make_unique<Dashboard>(DashboardActions{
            [] {},
            [this](const PortEntry& entry) { tasks->inspect(entry); },
            [this](const PortEntry& entry) { tasks->stop(entry); },
            [this](bool yes) { tasks->answer(yes); },
        }, [] { return ftxui::Dimensions{100, 30}; });
        dashboard->show(std::vector<PortEntry>{
            {Protocol::Tcp, "127.0.0.1", 4000, Pid{10}, std::string("node")},
            {Protocol::Tcp, "0.0.0.0", 5000, Problem::PermissionDenied, Problem::PermissionDenied},
        });
    }

    // Ends the other thread while everything that it uses still exists.
    void TearDown() override { tasks.reset(); }

    void press(const Event& event) { dashboard->OnEvent(event); }
    void press(char key) { press(Event::Character(key)); }

    std::string screen() {
        auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(100),
                                            ftxui::Dimension::Fixed(30));
        ftxui::Render(screen, dashboard->Render());
        return screen.ToString();
    }

    // Applies changes until this text is on the screen.
    bool wait_for(const std::string& text) {
        while (screen().find(text) == std::string::npos) {
            if (!apply_next()) return false;
        }
        return true;
    }

    bool apply_next() {
        std::unique_lock lock(mutex_);
        const auto ready = [this] { return !changes_.empty(); };
        if (!added_.wait_for(lock, std::chrono::seconds(10), ready)) return false;
        const auto change = std::move(changes_.front());
        changes_.pop();
        lock.unlock();
        change(*dashboard);
        return true;
    }

private:
    void push(ProcessTasks::Change change) {
        const std::lock_guard lock(mutex_);
        changes_.push(std::move(change));
        added_.notify_one();
    }

    std::mutex mutex_;
    std::condition_variable added_;
    std::queue<ProcessTasks::Change> changes_;
};

TEST_F(ProcessTasksTest, InspectsAProcess) {
    press(Event::Return);
    ASSERT_TRUE(wait_for("Esc Back"));
    EXPECT_THAT(screen(), HasSubstr("Name               node"));
    EXPECT_THAT(screen(), HasSubstr("Ports              TCP 127.0.0.1:4000"));
}

TEST_F(ProcessTasksTest, StopsOnlyAfterAYesAndThenUpdatesTheList) {
    press('k');
    ASSERT_TRUE(wait_for("Stop PID 10 (node)? [y/N]"));
    EXPECT_THAT(screen(), HasSubstr("Name               node"));
    EXPECT_THAT(platform.stops, IsEmpty());
    press('y');
    ASSERT_TRUE(wait_for("Esc Back"));
    EXPECT_THAT(screen(), HasSubstr("Stopped PID 10 (node)."));
    EXPECT_THAT(screen(), HasSubstr("Port 4000 is free."));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));
    press(Event::Escape);
    EXPECT_THAT(screen(), Not(HasSubstr("node")));
}

TEST_F(ProcessTasksTest, NoStopsNothing) {
    press('k');
    ASSERT_TRUE(wait_for("[y/N]"));
    press('n');
    ASSERT_TRUE(wait_for("Esc Back"));
    EXPECT_THAT(screen(), HasSubstr("Cancelled. Nothing was stopped."));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(ProcessTasksTest, StubbornProcessNeedsASecondYes) {
    platform.stubborn = {10};
    press('k');
    ASSERT_TRUE(wait_for("Stop PID 10 (node)? [y/N]"));
    press('y');
    ASSERT_TRUE(wait_for("Waiting up to 5 seconds."));
    // Pressed too early to be an answer.
    press('y');
    ASSERT_TRUE(wait_for("Force PID 10 (node) to stop? [y/N]"));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));
    press('y');
    ASSERT_TRUE(wait_for("Esc Back"));
    EXPECT_THAT(platform.stops,
                ElementsAre(Pair(10, StopMethod::Polite), Pair(10, StopMethod::Force)));
}

TEST_F(ProcessTasksTest, SaysThatTheStopIsForcedBeforeAsking) {
    platform.polite = false;
    platform.processes.at(10).name = std::string("docker-proxy");
    press('k');
    ASSERT_TRUE(wait_for("[y/N]"));
    EXPECT_THAT(screen(), HasSubstr("the stop is forced"));
    EXPECT_THAT(screen(), HasSubstr("may affect other containers"));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(ProcessTasksTest, RefusesProtectedAndUnknownProcesses) {
    platform.system_processes = {10};
    press('k');
    ASSERT_TRUE(wait_for("Esc Back"));
    EXPECT_THAT(screen(), HasSubstr("Refusing to stop PID 10 (node)"));
    press(Event::Escape);

    press(Event::ArrowDown);
    press('k');
    ASSERT_TRUE(wait_for("Esc Back"));
    EXPECT_THAT(screen(), HasSubstr("its process is not known: permission denied"));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(ProcessTasksTest, QuittingWhileAskingStopsNothing) {
    press('k');
    ASSERT_TRUE(wait_for("[y/N]"));
    tasks.reset();
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(ProcessTasksTest, QuittingDoesNotWaitForTheProcess) {
    platform.stubborn = {10};
    press('k');
    ASSERT_TRUE(wait_for("[y/N]"));
    press('y');
    ASSERT_TRUE(wait_for("Waiting up to 5 seconds."));
    const auto start = std::chrono::steady_clock::now();
    tasks.reset();
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(2));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));
}

TEST_F(ProcessTasksTest, PassesErrorsOn) {
    class Broken final : public portformance::testing::FakePlatform {
        Result<ProcessInfo> process_info(Pid) override { throw std::runtime_error("broken"); }
    } broken;
    std::exception_ptr caught;
    {
        ProcessTasks failing(broken, [](ProcessTasks::Change) {},
                             [&](std::exception_ptr thrown) { caught = thrown; });
        failing.inspect({Protocol::Tcp, "127.0.0.1", 4000, Pid{10}, std::string("node")});
    }
    ASSERT_TRUE(caught);
    EXPECT_THROW(std::rethrow_exception(caught), std::runtime_error);
}

}  // namespace
}  // namespace portformance::tui
