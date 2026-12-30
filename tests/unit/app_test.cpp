#include "cli/app.hpp"

#include <sstream>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cli/exit_code.hpp"

namespace portformance::cli {
namespace {

using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::StartsWith;

TEST(App, VersionPrintsNameAndNumber) {
    std::ostringstream out, err;
    EXPECT_EQ(run({"--version"}, out, err), kSuccess);
    EXPECT_THAT(out.str(), StartsWith("portformance "));
    EXPECT_THAT(err.str(), IsEmpty());
}

TEST(App, HelpPrintsUsage) {
    std::ostringstream out, err;
    EXPECT_EQ(run({"--help"}, out, err), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("--version"));
    EXPECT_THAT(err.str(), IsEmpty());
}

TEST(App, UnknownOptionIsWrongUsage) {
    std::ostringstream out, err;
    EXPECT_EQ(run({"--nonsense"}, out, err), kWrongUsage);
    EXPECT_THAT(out.str(), IsEmpty());
    EXPECT_THAT(err.str(), Not(IsEmpty()));
}

}  // namespace
}  // namespace portformance::cli
