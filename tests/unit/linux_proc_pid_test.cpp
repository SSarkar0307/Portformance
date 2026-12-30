#include "platform/linux/proc_pid.hpp"

#include <gtest/gtest.h>

namespace portformance::linux_proc {
namespace {

using namespace std::string_view_literals;

TEST(ProcStat, ReadsParentAndStartEvenWithAnAwkwardName) {
    const auto stat = parse_stat(
        "42 (a) S 9 (b c) S 7 42 42 0 -1 4194304 1 2 3 4 5 6 7 8 20 0 1 0 987654 1000 200\n");
    ASSERT_TRUE(stat);
    EXPECT_EQ(stat->parent_pid, 7u);
    EXPECT_EQ(stat->start_ticks, 987654u);
}

TEST(ProcStat, RejectsIncompleteContent) {
    EXPECT_FALSE(parse_stat(""));
    EXPECT_FALSE(parse_stat("42 (node) S 7 42"));
}

Stat stat_with(const std::string& state, const std::string& threads) {
    return parse_stat("9 (x) " + state + " 7 9 9 0 -1 0 1 2 3 4 5 6 7 8 20 0 " + threads +
                      " 0 100 0 0\n")
        .value();
}

TEST(ProcStat, KnowsWhenTheProcessHasExited) {
    EXPECT_FALSE(stat_with("S", "1").exited);
    EXPECT_TRUE(stat_with("Z", "1").exited);
    // Only the first thread has ended.
    EXPECT_FALSE(stat_with("Z", "3").exited);
}

ProcessInfo process(Pid pid, std::string name, Pid parent, Result<std::string> command) {
    return {pid,    std::move(name),      Problem::Unavailable, std::move(command),
            parent, Problem::Unavailable, Problem::Unavailable};
}

TEST(CoreProcess, ProtectsInitKernelThreadsAndServices) {
    const std::string command = "x";
    EXPECT_TRUE(is_core_process(process(1, "node", 0, command)));
    EXPECT_TRUE(is_core_process(process(50, "kworker/0:1", 2, Problem::Unavailable)));
    EXPECT_TRUE(is_core_process(process(50, "systemd-resolved", 1, command)));
    EXPECT_TRUE(is_core_process(process(50, "systemd-resolve", 1, command)));
}

TEST(CoreProcess, AllowsOrdinaryProcesses) {
    const std::string command = "x";
    EXPECT_FALSE(is_core_process(process(50, "node", 1, command)));
    EXPECT_FALSE(is_core_process(process(2, "node", 1, command)));
    EXPECT_FALSE(is_core_process(process(50, "systemd-socket-activate", 1, command)));
}

TEST(CommandLine, QuotesOnlyWhenNeeded) {
    EXPECT_EQ(join_command_line("node\0server.js\0--name\0my app\0"sv),
              "node server.js --name 'my app'");
    EXPECT_EQ(join_command_line("sh\0-c\0echo 'hi'\0"sv), "sh -c 'echo '\\''hi'\\'''");
    EXPECT_EQ(join_command_line("a\0\0b\0"sv), "a '' b");
}

TEST(CommandLine, KeepsARewrittenTitle) {
    EXPECT_EQ(join_command_line("nginx: master process\0\0\0"sv), "nginx: master process");
}

TEST(CommandLine, IsEmptyForKernelThreads) { EXPECT_EQ(join_command_line(""sv), ""); }

}  // namespace
}  // namespace portformance::linux_proc
