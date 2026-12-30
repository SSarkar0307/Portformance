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
using ::testing::Not;

class PortsCommand : public ::testing::Test {
protected:
    portformance::testing::FakePlatform platform;
    std::ostringstream out, err;

    void SetUp() override {
        platform.add_process(9132, "node");
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 4000, std::vector<Pid>{9132}},
            {Protocol::Udp, "::", 53, Problem::PermissionDenied},
        };
    }

    int run_app(std::vector<std::string> args) {
        args.insert(args.begin(), "ports");
        return run(std::move(args), &platform, out, err);
    }
};

TEST_F(PortsCommand, PrintsAnAlignedTable) {
    EXPECT_EQ(run_app({}), kSuccess);
    EXPECT_EQ(out.str(),
              "PORT  PROTO  PID   PROCESS            ADDRESS\n"
              "53    UDP    -     permission denied  ::\n"
              "4000  TCP    9132  node               127.0.0.1\n");
    EXPECT_THAT(err.str(), HasSubstr("higher permissions"));
}

TEST_F(PortsCommand, AppliesEveryFilter) {
    EXPECT_EQ(run_app({"--port", "4000", "--pid", "9132", "--name", "NOD", "--protocol", "TCP"}),
              kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("9132"));
    EXPECT_THAT(out.str(), Not(HasSubstr("permission denied")));
    EXPECT_THAT(err.str(), IsEmpty());
}

TEST_F(PortsCommand, PrintsJson) {
    EXPECT_EQ(run_app({"--json"}), kSuccess);
    EXPECT_EQ(nlohmann::json::parse(out.str()), nlohmann::json::parse(R"([
        {"protocol": "udp", "address": "::", "port": 53, "pid": null, "process_name": null,
         "problem": "permission denied"},
        {"protocol": "tcp", "address": "127.0.0.1", "port": 4000, "pid": 9132,
         "process_name": "node", "problem": null}])"));
    EXPECT_THAT(err.str(), IsEmpty());
}

TEST_F(PortsCommand, UnusedPortHasItsOwnExitCode) {
    EXPECT_EQ(run_app({"--port", "81"}), kNothingOnPort);
    EXPECT_THAT(out.str(), IsEmpty());
    EXPECT_EQ(err.str(), "Nothing is using port 81.\n");
}

TEST_F(PortsCommand, UnusedPortIsStillValidJson) {
    EXPECT_EQ(run_app({"--port", "81", "--json"}), kNothingOnPort);
    EXPECT_EQ(out.str(), "[]\n");
}

TEST_F(PortsCommand, NoMatchForOtherFiltersIsSuccess) {
    EXPECT_EQ(run_app({"--name", "missing"}), kSuccess);
    EXPECT_EQ(err.str(), "No matching ports.\n");
}

TEST_F(PortsCommand, RejectsBadValues) {
    const std::vector<std::vector<std::string>> cases = {
        {"--port", "0"},   {"--port", "65536"}, {"--port", "http"},     {"--port", "-1"},
        {"--pid", "-1"},   {"--pid", "x"},      {"--protocol", "icmp"}, {"--port"},
        {"4000"}};
    for (const auto& args : cases) {
        EXPECT_EQ(run_app(args), kWrongUsage) << ::testing::PrintToString(args);
    }
    EXPECT_THAT(out.str(), IsEmpty());
}

TEST_F(PortsCommand, ReportsALookupFailure) {
    platform.sockets = Problem::PermissionDenied;
    EXPECT_EQ(run_app({}), kPermissionDenied);
    platform.sockets = Problem::Unavailable;
    EXPECT_EQ(run_app({}), kFailure);
}

TEST_F(PortsCommand, NeutralisesControlCharactersInNames) {
    platform.add_process(9132, "\x1b[2Jbad\nname\xc2\x9b");
    EXPECT_EQ(run_app({"--port", "4000"}), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("?[2Jbad?name?"));
}

TEST_F(PortsCommand, JsonSurvivesInvalidUtf8) {
    platform.add_process(9132, "bad\xff");
    EXPECT_EQ(run_app({"--port", "4000", "--json"}), kSuccess);
    EXPECT_TRUE(nlohmann::json::accept(out.str()));
}

}  // namespace
}  // namespace portformance::cli
