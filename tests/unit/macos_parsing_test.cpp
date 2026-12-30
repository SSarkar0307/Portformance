#include "platform/macos/parsing.hpp"

#include <gtest/gtest.h>

namespace portformance::macos {
namespace {

using namespace std::string_view_literals;

std::string with_count(int count, std::string_view rest) {
    return std::string(reinterpret_cast<const char*>(&count), sizeof count) + std::string(rest);
}

TEST(MacArguments, StopsBeforeTheEnvironment) {
    EXPECT_EQ(parse_arguments(with_count(
                  3, "/usr/local/bin/node\0\0\0\0node\0server.js\0my app\0SECRET=1\0"sv)),
              "node server.js 'my app'");
}

TEST(MacArguments, KeepsEmptyArguments) {
    EXPECT_EQ(parse_arguments(with_count(3, "/bin/a\0a\0\0b\0SECRET=1\0"sv)), "a '' b");
}

TEST(MacArguments, SurvivesIncompleteContent) {
    EXPECT_EQ(parse_arguments(""), "");
    EXPECT_EQ(parse_arguments(with_count(0, "/bin/a\0\0SECRET=1\0"sv)), "");
    EXPECT_EQ(parse_arguments(with_count(2, "/bin/a"sv)), "");
    EXPECT_EQ(parse_arguments(with_count(2, "/bin/a\0\0"sv)), "");
    EXPECT_EQ(parse_arguments(with_count(5, "/bin/a\0a\0cut of"sv)), "a 'cut of'");
}

TEST(MacAddress, HidesTheInterfaceNumberInLinkLocalAddresses) {
    EXPECT_EQ(format_ipv6({0xfe, 0x80, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}), "fe80::1");
    EXPECT_EQ(format_ipv6({0xff, 0x02, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xfb}), "ff02::fb");
    EXPECT_EQ(format_ipv6({0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}),
              "2001:db8::1");
    EXPECT_EQ(format_ipv6({}), "::");
}

ProcessInfo process(Pid pid, std::string name, Result<std::string> executable) {
    return {pid,    std::move(name),      std::move(executable), Problem::Unavailable,
            Pid{1}, Problem::Unavailable, Problem::Unavailable};
}

TEST(MacCoreProcess, ProtectsTheSystem) {
    EXPECT_TRUE(is_core_process(process(0, "kernel_task", Problem::Unavailable)));
    EXPECT_TRUE(is_core_process(process(1, "launchd", std::string("/sbin/launchd"))));
    EXPECT_TRUE(is_core_process(process(80, "configd", std::string("/usr/libexec/configd"))));
    EXPECT_TRUE(is_core_process(process(80, "configd", Problem::Unavailable)));
}

TEST(MacCoreProcess, AllowsOrdinaryProcesses) {
    EXPECT_FALSE(is_core_process(process(80, "node", std::string("/usr/local/bin/node"))));
    EXPECT_FALSE(is_core_process(process(80, "powerd", std::string("/Users/a/powerd"))));
    EXPECT_FALSE(is_core_process(process(
        80, "ControlCenter",
        std::string("/System/Library/CoreServices/ControlCenter.app/Contents/MacOS/ControlCenter"))));
}

}  // namespace
}  // namespace portformance::macos
