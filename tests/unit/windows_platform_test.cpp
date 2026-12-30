#include <gtest/gtest.h>

#include "platform/platform.hpp"

namespace portformance {
namespace {

ProcessInfo process(Pid pid, std::string name) {
    return {pid,
            std::move(name),
            Problem::Unavailable,
            Problem::Unavailable,
            Problem::Unavailable,
            Problem::Unavailable,
            Problem::Unavailable};
}

TEST(WindowsPlatform, ProtectsSystemProcesses) {
    const auto platform = make_platform();
    EXPECT_TRUE(platform->is_system_process(process(0, "[System Process]")));
    EXPECT_TRUE(platform->is_system_process(process(4, "System")));
    EXPECT_TRUE(platform->is_system_process(process(900, "lsass.exe")));
    EXPECT_TRUE(platform->is_system_process(process(900, "SvcHost.exe")));
    EXPECT_FALSE(platform->is_system_process(process(900, "node.exe")));
    EXPECT_FALSE(platform->is_system_process(process(900, "my-svchost.exe")));
}

TEST(WindowsPlatform, DoesNotRoundPids) {
    // Windows itself opens this process for the next three numbers as well.
    const auto platform = make_platform();
    const Pid own = platform->own_pid();
    EXPECT_TRUE(platform->process_info(own).ok());
    for (Pid extra = 1; extra <= 3; ++extra) {
        EXPECT_FALSE(platform->process_info(own + extra).ok());
        EXPECT_FALSE(platform->open_process(own + extra).ok());
    }
}

}  // namespace
}  // namespace portformance
