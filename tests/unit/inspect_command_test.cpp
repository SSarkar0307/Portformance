#include <sstream>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "cli/app.hpp"
#include "cli/exit_code.hpp"
#include "fake_platform.hpp"

namespace portformance::cli {
namespace {

using ::testing::HasSubstr;
using ::testing::IsEmpty;

using Pids = std::vector<Pid>;

class InspectCommand : public ::testing::Test {
protected:
    portformance::testing::FakePlatform platform;
    std::ostringstream out, err;

    void SetUp() override {
        platform.add_process(7, "bash");
        platform.add_process(9132, "node");
        auto& node = platform.processes.at(9132);
        node.executable = std::string("/usr/bin/node");
        node.command_line = std::string("node server.js");
        node.parent_pid = Pid{7};
        node.working_directory = Problem::PermissionDenied;
        node.start_time = StartTime{5, std::chrono::system_clock::from_time_t(1'700'000'000)};
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 4000, Pids{9132}},
            {Protocol::Tcp, "::1", 4001, Pids{9132}},
            {Protocol::Udp, "0.0.0.0", 53, Problem::PermissionDenied},
        };
    }

    int run_app(std::vector<std::string> args) {
        args.insert(args.begin(), "inspect");
        return run(std::move(args), &platform, out, err);
    }
};

TEST_F(InspectCommand, PrintsEveryFieldAndMarksTheHiddenOne) {
    EXPECT_EQ(run_app({"4000"}), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("Name               node\n"
                                     "PID                9132\n"
                                     "Executable         /usr/bin/node\n"
                                     "Command line       node server.js\n"
                                     "Parent             7 (bash)\n"
                                     "Working directory  permission denied\n"
                                     "Started            2023-11-1"));
    EXPECT_THAT(out.str(), HasSubstr("Ports              TCP 127.0.0.1:4000, TCP [::1]:4001\n"));
    EXPECT_THAT(err.str(), HasSubstr("higher permissions"));
}

TEST_F(InspectCommand, PidGivesTheSameDetailsAsPort) {
    EXPECT_EQ(run_app({"4000"}), kSuccess);
    const auto by_port = out.str();
    out.str("");
    EXPECT_EQ(run_app({"--pid", "9132"}), kSuccess);
    EXPECT_EQ(out.str(), by_port);
}

TEST_F(InspectCommand, ListsEveryProcessOnASharedPort) {
    platform.sockets = std::vector<Socket>{{Protocol::Tcp, "0.0.0.0", 80, Pids{9132, 7}}};
    EXPECT_EQ(run_app({"80"}), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("2 processes are using port 80."));
    EXPECT_THAT(out.str(), HasSubstr("PID                7\n"));
    EXPECT_THAT(out.str(), HasSubstr("PID                9132\n"));
}

TEST_F(InspectCommand, PrintsJson) {
    EXPECT_EQ(run_app({"4000", "--json"}), kSuccess);
    const auto report = nlohmann::json::parse(out.str());
    ASSERT_EQ(report["processes"].size(), 1u);
    const auto& process = report["processes"][0];
    EXPECT_EQ(process["pid"], 9132);
    EXPECT_EQ(process["parent_name"], "bash");
    EXPECT_EQ(process["start_time"], "2023-11-14T22:13:20Z");
    EXPECT_TRUE(process["working_directory"].is_null());
    EXPECT_EQ(process["problems"], nlohmann::json({{"working_directory", "permission denied"}}));
    EXPECT_EQ(process["ports"].size(), 2u);
    EXPECT_THAT(report["unknown_owners"], IsEmpty());
    EXPECT_THAT(err.str(), IsEmpty());
}

TEST_F(InspectCommand, UnreadableOwnerIsPermissionDenied) {
    EXPECT_EQ(run_app({"53"}), kPermissionDenied);
    EXPECT_THAT(out.str(), HasSubstr("UDP 0.0.0.0:53 is in use"));
    EXPECT_THAT(err.str(), HasSubstr("higher permissions"));
}

TEST_F(InspectCommand, UnusedPortAndMissingPid) {
    EXPECT_EQ(run_app({"81"}), kNothingOnPort);
    EXPECT_EQ(run_app({"--pid", "99"}), kFailure);
    EXPECT_THAT(out.str(), IsEmpty());
    EXPECT_EQ(err.str(), "Nothing is using port 81.\nThere is no process with PID 99.\n");
}

TEST_F(InspectCommand, ReportsAProcessThatJustExited) {
    platform.processes.erase(9132);
    EXPECT_EQ(run_app({"4000"}), kFailure);
    EXPECT_THAT(out.str(), HasSubstr("PID 9132: process has exited"));
}

TEST_F(InspectCommand, NeedsExactlyOneTarget) {
    EXPECT_EQ(run_app({}), kWrongUsage);
    EXPECT_EQ(run_app({"4000", "--pid", "9132"}), kWrongUsage);
    EXPECT_EQ(run_app({"0"}), kWrongUsage);
    EXPECT_EQ(run_app({"70000"}), kWrongUsage);
    EXPECT_THAT(out.str(), IsEmpty());
}

}  // namespace
}  // namespace portformance::cli
