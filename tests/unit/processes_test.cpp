#include "core/processes.hpp"

#include <gtest/gtest.h>

#include "fake_platform.hpp"

namespace portformance {
namespace {

using Pids = std::vector<Pid>;

class Inspect : public ::testing::Test {
protected:
    testing::FakePlatform platform;

    void SetUp() override {
        platform.add_process(1, "init");
        platform.add_process(10, "node");
        platform.add_process(20, "nginx");
        platform.processes.at(10).parent_pid = Pid{1};
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 4000, Pids{20}},
            {Protocol::Tcp, "127.0.0.2", 4000, Pids{10}},
            {Protocol::Tcp, "0.0.0.0", 9000, Pids{10}},
            {Protocol::Tcp, "0.0.0.0", 22, Problem::PermissionDenied},
        };
    }
};

TEST_F(Inspect, PortListsEveryOwnerWithAllItsPorts) {
    const auto result = inspect_port(platform, 4000).value();
    ASSERT_EQ(result.owners.size(), 2u);
    EXPECT_TRUE(result.unknown_owners.empty());
    EXPECT_EQ(result.owners[0].pid, 10u);
    EXPECT_EQ(result.owners[0].details.value().ports.value().size(), 2u);
    EXPECT_EQ(result.owners[0].details.value().parent_name, Result<std::string>("init"));
    EXPECT_EQ(result.owners[1].pid, 20u);
}

TEST_F(Inspect, PortKeepsUnknownOwners) {
    const auto result = inspect_port(platform, 22).value();
    EXPECT_TRUE(result.owners.empty());
    ASSERT_EQ(result.unknown_owners.size(), 1u);
    EXPECT_FALSE(result.port_is_free());
}

TEST_F(Inspect, UnusedPortIsFree) {
    EXPECT_TRUE(inspect_port(platform, 81).value().port_is_free());
}

TEST_F(Inspect, KeepsAnOwnerThatExitedDuringTheLookup) {
    platform.processes.erase(20);
    const auto result = inspect_port(platform, 4000).value();
    ASSERT_EQ(result.owners.size(), 2u);
    EXPECT_FALSE(result.owners[1].details.ok());
    EXPECT_EQ(result.owners[1].details.problem(), Problem::ProcessExited);
}

TEST_F(Inspect, ProcessWithoutPorts) {
    const auto result = inspect_process(platform, 1);
    ASSERT_TRUE(result);
    EXPECT_TRUE(result.value().ports.value().empty());
}

TEST_F(Inspect, DoesNotClaimAnUnreadableProcessHasNoPorts) {
    const auto original = platform.processes.at(1);
    // Which fields are protected depends on the system.
    for (const auto field : {&ProcessInfo::executable, &ProcessInfo::working_directory}) {
        platform.processes.at(1) = original;
        platform.processes.at(1).*field = Problem::PermissionDenied;
        const auto result = inspect_process(platform, 1);
        ASSERT_TRUE(result);
        ASSERT_FALSE(result.value().ports.ok());
        EXPECT_EQ(result.value().ports.problem(), Problem::PermissionDenied);
    }
}

TEST_F(Inspect, ProcessIsStillShownWhenPortsCannotBeListed) {
    platform.sockets = Problem::Unavailable;
    const auto result = inspect_process(platform, 10);
    ASSERT_TRUE(result);
    EXPECT_FALSE(result.value().ports.ok());
}

TEST_F(Inspect, MissingProcess) {
    EXPECT_EQ(inspect_process(platform, 99).problem(), Problem::ProcessExited);
}

}  // namespace
}  // namespace portformance
