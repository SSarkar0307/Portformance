#include <sstream>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cli/app.hpp"
#include "cli/exit_code.hpp"
#include "fake_platform.hpp"

namespace portformance::cli {
namespace {

using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::Pair;

using Pids = std::vector<Pid>;

class KillCommandTest : public ::testing::Test {
protected:
    portformance::testing::FakePlatform platform;
    std::ostringstream out, err;
    Sleep sleep = [](std::chrono::milliseconds) {};

    void SetUp() override {
        add(10, "node", 100);
        add(20, "nginx", 100);
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 4000, Pids{10}},
            {Protocol::Tcp, "0.0.0.0", 80, Pids{10, 20}},
            {Protocol::Tcp, "0.0.0.0", 22, Problem::PermissionDenied},
        };
    }

    void add(Pid pid, std::string name, std::uint64_t start) {
        platform.add_process(pid, std::move(name));
        platform.processes.at(pid).start_time = StartTime{start, {}};
    }

    // Runs with a terminal where the user types `answers`.
    int answer(const std::string& answers, std::vector<std::string> args) {
        std::istringstream input(answers);
        args.insert(args.begin(), "kill");
        return run(std::move(args), &platform, out, err, {&input, sleep});
    }

    // Runs as a script would, with no terminal.
    int script(std::vector<std::string> args) {
        args.insert(args.begin(), "kill");
        return run(std::move(args), &platform, out, err, {nullptr, sleep});
    }
};

TEST_F(KillCommandTest, ShowsTheProcessAsksAndConfirmsThePortIsFree) {
    EXPECT_EQ(answer("y\n", {"4000"}), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("Name               node\n"));
    EXPECT_THAT(out.str(), HasSubstr("Stop PID 10 (node)? [y/N] "));
    EXPECT_THAT(out.str(), HasSubstr("Stopped PID 10 (node).\nPort 4000 is free.\n"));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));
}

TEST_F(KillCommandTest, AnythingButYesCancels) {
    for (const char* text : {"n\n", "\n", "", "yep\n", "4000\n"}) {
        EXPECT_EQ(answer(text, {"4000"}), kFailure) << text;
        EXPECT_EQ(answer(text, {"4000", "--force"}), kFailure) << text;
    }
    EXPECT_THAT(out.str(), HasSubstr("Cancelled. Nothing was stopped."));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(KillCommandTest, RefusesToRunWithoutATerminalOrYes) {
    EXPECT_EQ(script({"4000"}), kWrongUsage);
    EXPECT_EQ(script({"4000", "--force"}), kWrongUsage);
    EXPECT_THAT(err.str(), HasSubstr("--yes"));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(KillCommandTest, YesSkipsTheQuestion) {
    EXPECT_EQ(script({"4000", "--yes"}), kSuccess);
    EXPECT_THAT(out.str(), Not(HasSubstr("[y/N]")));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));
}

TEST_F(KillCommandTest, StubbornProcessNeedsASecondConfirmation) {
    platform.stubborn = {10};
    EXPECT_EQ(answer("y\nn\n", {"4000"}), kFailure);
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));

    platform.stops.clear();
    EXPECT_EQ(answer("y\ny\n", {"4000"}), kSuccess);
    EXPECT_THAT(platform.stops,
                ElementsAre(Pair(10, StopMethod::Polite), Pair(10, StopMethod::Force)));
}

TEST_F(KillCommandTest, YesAloneNeverForces) {
    platform.stubborn = {10};
    EXPECT_EQ(script({"4000", "--yes"}), kFailure);
    EXPECT_THAT(err.str(), HasSubstr("--force --yes"));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));
}

TEST_F(KillCommandTest, ForceSkipsThePoliteStop) {
    platform.stubborn = {10};
    EXPECT_EQ(answer("y\n", {"4000", "--force"}), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("cannot save its work"));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Force)));
}

TEST_F(KillCommandTest, ForceOnlySystemSaysSoBeforeAsking) {
    platform.polite = false;
    EXPECT_EQ(answer("y\n", {"4000"}), kSuccess);
    const auto notice = out.str().find("the stop is forced");
    ASSERT_NE(notice, std::string::npos);
    EXPECT_LT(notice, out.str().find("[y/N]"));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Force)));
}

TEST_F(KillCommandTest, ForceOnlySystemNeedsBothFlagsInScripts) {
    platform.polite = false;
    EXPECT_EQ(script({"4000", "--yes"}), kWrongUsage);
    EXPECT_THAT(platform.stops, IsEmpty());
    EXPECT_EQ(script({"4000", "--yes", "--force"}), kSuccess);
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Force)));
}

TEST_F(KillCommandTest, SharedPortAsksForAPidAndReportsTheOtherProcess) {
    EXPECT_EQ(answer("99\n20\ny\n", {"80"}), kFailure);
    EXPECT_THAT(out.str(), HasSubstr("2 processes are using port 80:"));
    EXPECT_THAT(out.str(), HasSubstr("That PID is not in the list."));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(20, StopMethod::Polite)));
    // The fake keeps the shared socket, as the other process still holds it.
    EXPECT_THAT(err.str(), HasSubstr("TCP 0.0.0.0:80 is still in use by PID 10 (node)."));
}

TEST_F(KillCommandTest, SharedPortCanBeCancelled) {
    EXPECT_EQ(answer("\n", {"80"}), kFailure);
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(KillCommandTest, SharedPortNeedsAPidInScripts) {
    EXPECT_EQ(script({"80", "--yes", "--force"}), kWrongUsage);
    EXPECT_THAT(err.str(), HasSubstr("--pid"));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(KillCommandTest, StopsByPid) {
    platform.sockets = std::vector<Socket>{};
    EXPECT_EQ(script({"--pid", "10", "--yes"}), kSuccess);
    EXPECT_THAT(platform.stops, ElementsAre(Pair(10, StopMethod::Polite)));
    EXPECT_THAT(out.str(), Not(HasSubstr("is free")));
}

TEST_F(KillCommandTest, WarnsAboutDockerBeforeAsking) {
    add(10, "docker-proxy", 100);
    EXPECT_EQ(answer("n\n", {"4000"}), kFailure);
    const auto warning = out.str().find("may affect other containers");
    ASSERT_NE(warning, std::string::npos);
    EXPECT_LT(warning, out.str().find("[y/N]"));
}

TEST_F(KillCommandTest, RefusesProtectedProcessesEvenWithEveryFlag) {
    platform.system_processes = {10};
    EXPECT_EQ(script({"4000", "--yes", "--force"}), kFailure);
    EXPECT_THAT(err.str(), HasSubstr("Refusing to stop PID 10 (node)"));
    platform.system_processes.clear();
    platform.own = 10;
    EXPECT_EQ(script({"4000", "--yes", "--force"}), kFailure);
    EXPECT_THAT(platform.stops, IsEmpty());
}

// Hands the PID to another process while the user is deciding.
class ReusingInput : public std::streambuf {
public:
    explicit ReusingInput(std::function<void()> action) : action_(std::move(action)) {}

protected:
    int_type underflow() override {
        if (done_) return traits_type::eof();
        done_ = true;
        action_();
        setg(text_, text_, text_ + 2);
        return traits_type::to_int_type(text_[0]);
    }

private:
    std::function<void()> action_;
    bool done_ = false;
    char text_[3] = "y\n";
};

TEST_F(KillCommandTest, CancelsWhenThePidIsReusedWhileAsking) {
    ReusingInput buffer([this] { add(10, "postgres", 200); });
    std::istream input(&buffer);
    EXPECT_EQ(run({"kill", "4000"}, &platform, out, err, {&input, sleep}), kFailure);
    EXPECT_THAT(err.str(), HasSubstr("now belongs to another process"));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(KillCommandTest, ProcessThatExitsWhileAskingLeavesThePortFree) {
    ReusingInput buffer([this] { platform.remove_process(10); });
    std::istream input(&buffer);
    platform.sockets = std::vector<Socket>{{Protocol::Tcp, "127.0.0.1", 4000, Pids{10}}};
    EXPECT_EQ(run({"kill", "4000"}, &platform, out, err, {&input, sleep}), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("Port 4000 is free."));
}

TEST_F(KillCommandTest, UsesTheDocumentedExitCodes) {
    EXPECT_EQ(script({"81", "--yes"}), kNothingOnPort);
    EXPECT_EQ(script({"22", "--yes"}), kPermissionDenied);
    EXPECT_EQ(script({"--pid", "77", "--yes"}), kFailure);
    EXPECT_EQ(script({"--yes"}), kWrongUsage);
    EXPECT_EQ(script({"4000", "--pid", "10", "--yes"}), kWrongUsage);
    platform.stop_problem = Problem::PermissionDenied;
    EXPECT_EQ(script({"4000", "--yes"}), kPermissionDenied);
    EXPECT_THAT(platform.stops, IsEmpty());
}

}  // namespace
}  // namespace portformance::cli
