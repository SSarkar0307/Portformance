#include "platform/command_line.hpp"

#include <gtest/gtest.h>

namespace portformance {
namespace {

using namespace std::string_view_literals;

TEST(CommandLine, QuotesOnlyWhenNeeded) {
    EXPECT_EQ(join_command_line("node\0server.js\0--name\0my app\0"sv),
              "node server.js --name 'my app'");
    EXPECT_EQ(join_command_line("sh\0-c\0echo 'hi'\0"sv), "sh -c 'echo '\\''hi'\\'''");
    EXPECT_EQ(join_command_line("a\0\0b\0"sv), "a '' b");
}

TEST(CommandLine, KeepsARewrittenTitle) {
    EXPECT_EQ(join_command_line("nginx: master process\0\0\0"sv), "nginx: master process");
}

TEST(CommandLine, IsEmptyWithoutArguments) { EXPECT_EQ(join_command_line(""sv), ""); }

}  // namespace
}  // namespace portformance
