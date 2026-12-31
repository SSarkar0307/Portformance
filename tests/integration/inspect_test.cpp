#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <chrono>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <thread>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cli/app.hpp"
#include "cli/exit_code.hpp"
#include "core/ports.hpp"
#include "core/processes.hpp"
#include "helper_process.hpp"
#ifdef __APPLE__
#include "without_privileges.hpp"
#endif

namespace portformance {
namespace {

using testing::HelperProcess;
using testing::kSecondAddress;
using ::testing::ElementsAre;
using ::testing::HasSubstr;

#ifdef _WIN32
constexpr const char* kHelperName = "port_helper.exe";
#else
constexpr const char* kHelperName = "port_helper";
#endif

class Integration : public ::testing::Test {
protected:
    std::unique_ptr<Platform> platform = make_platform();

    std::vector<PortEntry> entries_on(std::uint16_t port, std::optional<Protocol> protocol = {}) {
        PortFilter filter;
        filter.port = port;
        filter.protocol = protocol;
        return list_ports(*platform, filter).value();
    }

    static PortEntry entry(Protocol protocol, std::string address, const HelperProcess& helper) {
        return {protocol, std::move(address), helper.port(), helper.pid(),
                std::string(kHelperName)};
    }
};

TEST_F(Integration, MatchesTheRightProcessToEachPort) {
    const HelperProcess first({"tcp", "127.0.0.1", "0"});
    const HelperProcess second({"tcp", "0.0.0.0", "0"});
    const HelperProcess udp({"udp", "127.0.0.1", "0"});

    EXPECT_THAT(entries_on(first.port(), Protocol::Tcp),
                ElementsAre(entry(Protocol::Tcp, "127.0.0.1", first)));
    EXPECT_THAT(entries_on(second.port(), Protocol::Tcp),
                ElementsAre(entry(Protocol::Tcp, "0.0.0.0", second)));
    EXPECT_THAT(entries_on(udp.port(), Protocol::Udp),
                ElementsAre(entry(Protocol::Udp, "127.0.0.1", udp)));
}

TEST_F(Integration, ListsIpv6) {
    std::optional<HelperProcess> helper;
    try {
        helper.emplace(std::vector<std::string>{"tcp", "::1", "0"});
    } catch (const std::runtime_error&) {
        GTEST_SKIP() << "IPv6 is not available here";
    }
    EXPECT_THAT(entries_on(helper->port(), Protocol::Tcp),
                ElementsAre(entry(Protocol::Tcp, "::1", *helper)));
}

TEST_F(Integration, SeparatesTheSamePortAtDifferentAddresses) {
    const HelperProcess first({"tcp", "127.0.0.1", "0"});
    const HelperProcess second({"tcp", kSecondAddress, std::to_string(first.port())});

    EXPECT_THAT(entries_on(first.port(), Protocol::Tcp),
                ElementsAre(entry(Protocol::Tcp, "127.0.0.1", first),
                            entry(Protocol::Tcp, kSecondAddress, second)));
}

TEST_F(Integration, InspectListsEveryProcessSharingAPort) {
    const HelperProcess first({"tcp", "127.0.0.1", "0", "--reuse-port"});
    const HelperProcess second(
        {"tcp", "127.0.0.1", std::to_string(first.port()), "--reuse-port"});

    std::vector<Pid> pids;
    const auto inspection = inspect_port(*platform, first.port()).value();
    for (const auto& owner : inspection.owners) {
        EXPECT_TRUE(owner.details.ok());
        pids.push_back(owner.pid);
    }
    EXPECT_THAT(pids, ::testing::UnorderedElementsAre(first.pid(), second.pid()));
}

TEST_F(Integration, InspectReadsEveryField) {
    const auto before = std::chrono::system_clock::now();
    const HelperProcess helper({"tcp", "127.0.0.1", "0"});
    const auto after = std::chrono::system_clock::now();

    const auto details = inspect_process(*platform, helper.pid()).value();
    const auto& info = details.info;
    EXPECT_EQ(info.name, Result<std::string>(kHelperName));
    EXPECT_TRUE(std::filesystem::equivalent(info.executable.value(), PORT_HELPER_PATH));
    EXPECT_EQ(info.command_line, Result<std::string>(helper.command_line()));
    EXPECT_EQ(info.parent_pid, Result<Pid>(platform->own_pid()));
    EXPECT_TRUE(details.parent_name.ok());
    EXPECT_EQ(info.working_directory,
              Result<std::string>(std::filesystem::current_path().string()));
    EXPECT_THAT(details.ports.value(), ElementsAre(entry(Protocol::Tcp, "127.0.0.1", helper)));

    // Linux rounds the boot time to a second, so the result can be slightly off.
    ASSERT_TRUE(info.start_time.ok());
    EXPECT_GE(info.start_time.value().time, before - std::chrono::seconds(2));
    EXPECT_LE(info.start_time.value().time, after + std::chrono::seconds(2));
}

TEST_F(Integration, StartTimeIsStableForOneProcess) {
    const HelperProcess helper({"tcp", "127.0.0.1", "0"});
    const auto first = platform->process_info(helper.pid()).value().start_time;
    const auto second = platform->process_info(helper.pid()).value().start_time;
    ASSERT_TRUE(first.ok());
    EXPECT_EQ(first, second);
}

TEST_F(Integration, ReportsAProcessThatHasExited) {
    HelperProcess helper({"tcp", "127.0.0.1", "0"});
    const Pid pid = helper.pid();
    const auto port = helper.port();
    helper.stop();

    const auto details = inspect_process(*platform, pid);
    ASSERT_FALSE(details.ok());
    EXPECT_EQ(details.problem(), Problem::ProcessExited);
    EXPECT_TRUE(entries_on(port, Protocol::Tcp).empty());
}

#ifdef _WIN32

TEST_F(Integration, MarksTheDetailsThatCannotBeRead) {
    const HelperProcess helper({"tcp", "127.0.0.1", "0", "--private"});
    const auto details = inspect_process(*platform, helper.pid()).value();
    if (details.info.executable) GTEST_SKIP() << "this user can read every process";

    // Windows tells everyone who owns a port, and what every process is called.
    EXPECT_THAT(details.ports.value(), ElementsAre(entry(Protocol::Tcp, "127.0.0.1", helper)));
    EXPECT_EQ(details.info.name, Result<std::string>(kHelperName));
    EXPECT_EQ(details.info.parent_pid, Result<Pid>(platform->own_pid()));

    EXPECT_EQ(details.info.executable, Result<std::string>(Problem::PermissionDenied));
    EXPECT_EQ(details.info.command_line, Result<std::string>(Problem::PermissionDenied));
    EXPECT_EQ(details.info.working_directory, Result<std::string>(Problem::PermissionDenied));
    EXPECT_EQ(details.info.start_time, Result<StartTime>(Problem::PermissionDenied));

    std::ostringstream out, err;
    EXPECT_EQ(cli::run({"inspect", std::to_string(helper.port())}, platform.get(), out, err),
              cli::kSuccess);
    EXPECT_THAT(err.str(), HasSubstr("higher permissions"));
}

#else

TEST_F(Integration, KeepsAPortWhoseOwnerCannotBeRead) {
#ifdef __APPLE__
    if (geteuid() != 0) GTEST_SKIP() << "starting another user's process needs root";
    const HelperProcess helper({"tcp", "127.0.0.1", "0"});
    const testing::WithoutPrivileges nobody;
    ASSERT_TRUE(nobody.ok());
#else
    if (geteuid() == 0) GTEST_SKIP() << "root can read every process";
    const HelperProcess helper({"tcp", "127.0.0.1", "0", "--private"});
#endif

    EXPECT_THAT(entries_on(helper.port(), Protocol::Tcp),
                ElementsAre(PortEntry{Protocol::Tcp, "127.0.0.1", helper.port(),
                                      Problem::PermissionDenied, Problem::PermissionDenied}));

    std::ostringstream out, err;
    EXPECT_EQ(cli::run({"inspect", std::to_string(helper.port())}, platform.get(), out, err),
              cli::kPermissionDenied);
    EXPECT_THAT(err.str(), HasSubstr("higher permissions"));

    // Its PID was given, so the fields that are public must still be shown.
    const auto details = inspect_process(*platform, helper.pid()).value();
    EXPECT_EQ(details.info.name, Result<std::string>(kHelperName));
#ifdef __APPLE__
    EXPECT_TRUE(details.info.executable.ok());
    EXPECT_TRUE(details.info.start_time.ok());
    EXPECT_EQ(details.info.command_line, Result<std::string>(Problem::PermissionDenied));
#else
    EXPECT_EQ(details.info.executable, Result<std::string>(Problem::PermissionDenied));
#endif
    EXPECT_EQ(details.info.working_directory, Result<std::string>(Problem::PermissionDenied));
    EXPECT_EQ(details.ports, Result<std::vector<PortEntry>>(Problem::PermissionDenied));
}

#endif

#ifndef _WIN32

// The dashboard reads every process again and again, so sooner or later one ends
// between opening and reading its files. That must not throw.
TEST_F(Integration, SurvivesProcessesThatExitWhileTheyAreRead) {
    for (int i = 0; i < 300; ++i) {
        const pid_t child = fork();
        if (child == 0) _exit(0);
        const auto pid = static_cast<Pid>(child);
        // Another thread removes the process while this one reads it.
        std::thread reaper([child] { waitpid(child, nullptr, 0); });
        try {
            for (int j = 0; j < 100 && platform->process_info(pid); ++j) {}
        } catch (const std::exception& error) {
            ADD_FAILURE() << error.what();
        }
        reaper.join();
    }
}

#endif

}  // namespace
}  // namespace portformance
