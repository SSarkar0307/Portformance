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
