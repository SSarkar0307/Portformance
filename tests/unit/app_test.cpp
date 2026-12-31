#include "cli/app.hpp"

#include <sstream>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "cli/exit_code.hpp"
#include "fake_platform.hpp"

namespace portformance::cli {
namespace {

using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::StartsWith;

TEST(App, VersionPrintsNameAndNumber) {
    std::ostringstream out, err;
    EXPECT_EQ(run({"--version"}, nullptr, out, err), kSuccess);
    EXPECT_THAT(out.str(), StartsWith("portformance "));
    EXPECT_THAT(err.str(), IsEmpty());
}

TEST(App, HelpPrintsUsage) {
    std::ostringstream out, err;
    EXPECT_EQ(run({"--help"}, nullptr, out, err), kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("--version"));
    EXPECT_THAT(err.str(), IsEmpty());
}

TEST(App, UnknownOptionIsWrongUsage) {
    std::ostringstream out, err;
    EXPECT_EQ(run({"--nonsense"}, nullptr, out, err), kWrongUsage);
    EXPECT_THAT(out.str(), IsEmpty());
    EXPECT_THAT(err.str(), Not(IsEmpty()));
}

TEST(App, CommandOnAnUnsupportedSystemFails) {
    std::ostringstream out, err;
    EXPECT_EQ(run({"ports"}, nullptr, out, err), kFailure);
    EXPECT_THAT(err.str(), HasSubstr("not supported"));
}

TEST(App, OpensTheDashboardWithoutACommand) {
    portformance::testing::FakePlatform platform;
    std::ostringstream out, err;
    Platform* shown = nullptr;
    Terminal terminal;
    terminal.dashboard = [&](Platform& given) {
        shown = &given;
        return 7;
    };
    EXPECT_EQ(run({}, &platform, out, err, terminal), 7);
    EXPECT_EQ(shown, &platform);
}

TEST(App, DashboardNeedsATerminal) {
    portformance::testing::FakePlatform platform;
    std::ostringstream out, err;
    EXPECT_EQ(run({}, &platform, out, err), kWrongUsage);
    EXPECT_THAT(out.str(), IsEmpty());
    EXPECT_THAT(err.str(), HasSubstr("needs a terminal"));
}

}  // namespace
}  // namespace portformance::cli
