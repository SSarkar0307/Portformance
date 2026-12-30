#include "core/stop.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fake_platform.hpp"

namespace portformance {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::Pair;
using ::testing::SizeIs;

using Pids = std::vector<Pid>;
using std::chrono::milliseconds;

constexpr Pid kNode = 10;

class Stop : public ::testing::Test {
protected:
    testing::FakePlatform platform;
    milliseconds slept{0};
    const Sleep sleep = [this](milliseconds duration) { slept += duration; };

    void SetUp() override {
        add(kNode, "node", 100);
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 4000, Pids{kNode}},
            {Protocol::Tcp, "127.0.0.1", 5000, Pids{kNode}},
        };
    }

    void add(Pid pid, std::string name, std::uint64_t start) {
        platform.add_process(pid, std::move(name));
        platform.processes.at(pid).start_time = StartTime{start, {}};
    }

    StopPlan plan(Pid pid = kNode, std::optional<std::uint16_t> port = {}) {
        return std::get<StopPlan>(prepare_stop(platform, pid, port));
    }

    StopRefusal refusal(Pid pid) { return std::get<StopRefusal>(prepare_stop(platform, pid)); }
};

TEST_F(Stop, PlanDescribesTheProcessAndStopsNothing) {
    const auto result = plan();
    EXPECT_EQ(result.pid(), kNode);
    EXPECT_EQ(result.process().info.name, Result<std::string>("node"));
    EXPECT_FALSE(result.force_only());
    EXPECT_FALSE(result.owned_by_docker());
    EXPECT_THAT(result.ports().value(), SizeIs(2));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(Stop, PlanForAPortChecksOnlyThatPort) {
    const auto result = plan(kNode, 4000);
    ASSERT_THAT(result.ports().value(), SizeIs(1));
    EXPECT_EQ(result.ports().value()[0].port, 4000);
}

TEST_F(Stop, RefusesItselfAndSystemProcesses) {
    platform.own = kNode;
    EXPECT_EQ(refusal(kNode), StopRefusal::Itself);
    platform.own = 999;
    platform.system_processes = {kNode};
    EXPECT_EQ(refusal(kNode), StopRefusal::SystemProcess);
    add(0, "idle", 1);
    EXPECT_EQ(refusal(0), StopRefusal::SystemProcess);
}

TEST_F(Stop, RefusesAProcessItCannotIdentify) {
    EXPECT_EQ(refusal(77), StopRefusal::NotRunning);
    platform.processes.at(kNode).start_time = Problem::Unavailable;
    EXPECT_EQ(refusal(kNode), StopRefusal::CannotIdentify);
    platform.processes.at(kNode).start_time = Problem::PermissionDenied;
    EXPECT_EQ(refusal(kNode), StopRefusal::PermissionDenied);
}

TEST_F(Stop, WarnsAboutDocker) {
    for (const char* name : {"docker-proxy", "com.docker.backend.exe", "Docker Desktop.exe",
                             "containerd-shim-runc-v2"}) {
        add(20, name, 1);
        EXPECT_TRUE(plan(20).owned_by_docker()) << name;
    }
    add(20, "unknown", 1);
    platform.processes.at(20).executable = std::string("/usr/bin/docker-proxy");
    EXPECT_TRUE(plan(20).owned_by_docker());
    platform.processes.at(20).executable = std::string("/home/me/docker-proxy/app");
    EXPECT_FALSE(plan(20).owned_by_docker());
}

TEST_F(Stop, PoliteStopEndsTheProcess) {
    const auto target = plan();
    EXPECT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::Sent);
    EXPECT_TRUE(wait_for_exit(platform, target, kExitTimeout, sleep));
    EXPECT_EQ(slept, milliseconds(0));
    EXPECT_THAT(ports_still_in_use(platform, target, sleep).value(), IsEmpty());
    EXPECT_THAT(platform.stops, ElementsAre(Pair(kNode, StopMethod::Polite)));
}

TEST_F(Stop, StubbornProcessTimesOutAndIsNotForcedAutomatically) {
    platform.stubborn = {kNode};
    const auto target = plan();
    EXPECT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::Sent);
    EXPECT_FALSE(wait_for_exit(platform, target, kExitTimeout, sleep));
    EXPECT_EQ(slept, milliseconds(kExitTimeout));
    EXPECT_THAT(platform.stops, ElementsAre(Pair(kNode, StopMethod::Polite)));

    EXPECT_EQ(request_stop(platform, target, StopMethod::Force), StopRequest::Sent);
    EXPECT_TRUE(wait_for_exit(platform, target, kExitTimeout, sleep));
}

TEST_F(Stop, CancelsWhenThePidWasReused) {
    const auto target = plan();
    add(kNode, "postgres", 200);
    EXPECT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::ProcessChanged);
    EXPECT_EQ(request_stop(platform, target, StopMethod::Force), StopRequest::ProcessChanged);
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(Stop, CancelsWhenTheIdentityCanNoLongerBeRead) {
    const auto target = plan();
    platform.processes.at(kNode).start_time = Problem::Unavailable;
    EXPECT_EQ(request_stop(platform, target, StopMethod::Force), StopRequest::Failed);
    EXPECT_FALSE(wait_for_exit(platform, target, kExitTimeout, sleep));
    EXPECT_THAT(platform.stops, IsEmpty());
}

TEST_F(Stop, ReportsAProcessThatExitedByItself) {
    const auto target = plan();
    platform.remove_process(kNode);
    EXPECT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::AlreadyExited);
}

TEST_F(Stop, ReusedPidCountsAsExitedWhileWaiting) {
    const auto target = plan();
    add(kNode, "postgres", 200);
    EXPECT_TRUE(wait_for_exit(platform, target, kExitTimeout, sleep));
}

TEST_F(Stop, ReportsMissingPermission) {
    const auto target = plan();
    platform.stop_problem = Problem::PermissionDenied;
    EXPECT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::PermissionDenied);
}

TEST_F(Stop, ForceOnlySystemRejectsAPoliteStop) {
    platform.polite = false;
    const auto target = plan();
    EXPECT_TRUE(target.force_only());
    EXPECT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::NeedsForce);
    EXPECT_THAT(platform.stops, IsEmpty());
    EXPECT_EQ(request_stop(platform, target, StopMethod::Force), StopRequest::Sent);
}

TEST_F(Stop, NoticesAProcessThatWasRestarted) {
    const auto target = plan(kNode, 4000);
    ASSERT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::Sent);

    // The new process appears during the short wait before the check.
    const auto restart = [this](milliseconds) {
        add(11, "node", 300);
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 4000, Pids{11}},
            {Protocol::Udp, "127.0.0.1", 4000, Pids{11}},
            {Protocol::Tcp, "127.0.0.1", 6000, Pids{11}},
        };
    };
    const auto in_use = ports_still_in_use(platform, target, restart).value();
    ASSERT_THAT(in_use, SizeIs(1));
    EXPECT_EQ(in_use[0].pid, Result<Pid>(11));
    EXPECT_EQ(in_use[0].protocol, Protocol::Tcp);
}

TEST_F(Stop, DoesNotClaimAPortIsFreeWhenItCannotCheck) {
    const auto target = plan();
    platform.sockets = Problem::Unavailable;
    EXPECT_FALSE(ports_still_in_use(platform, target, sleep).ok());
}

TEST_F(Stop, DoesNotClaimUnreadablePortsAreFree) {
    platform.processes.at(kNode).executable = Problem::PermissionDenied;
    platform.sockets = std::vector<Socket>{
        {Protocol::Tcp, "127.0.0.1", 4000, Problem::PermissionDenied}};
    const auto target = plan();
    EXPECT_EQ(request_stop(platform, target, StopMethod::Polite), StopRequest::Sent);
    const auto in_use = ports_still_in_use(platform, target, sleep);
    ASSERT_FALSE(in_use.ok());
    EXPECT_EQ(in_use.problem(), Problem::PermissionDenied);
}

}  // namespace
}  // namespace portformance
