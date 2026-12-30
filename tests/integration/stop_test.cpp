#include "core/stop.hpp"

#include <limits>
#include <memory>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "helper_process.hpp"

namespace portformance {
namespace {

using testing::HelperProcess;
using ::testing::IsEmpty;

class StopIntegration : public ::testing::Test {
protected:
    std::unique_ptr<Platform> platform = make_platform();

    StopPlan plan(const HelperProcess& helper) {
        return std::get<StopPlan>(prepare_stop(*platform, helper.pid(), helper.port()));
    }
};

TEST_F(StopIntegration, StopFreesThePort) {
    const HelperProcess helper({"tcp", "127.0.0.1", "0"});
    const auto target = plan(helper);
    ASSERT_EQ(target.ports().value().size(), 1u);

    const auto method = target.force_only() ? StopMethod::Force : StopMethod::Polite;
    EXPECT_EQ(request_stop(*platform, target, method), StopRequest::Sent);
    EXPECT_TRUE(wait_for_exit(*platform, target));
    EXPECT_THAT(ports_still_in_use(*platform, target).value(), IsEmpty());
}

#ifdef _WIN32

TEST_F(StopIntegration, PoliteStopIsRejected) {
    HelperProcess helper({"tcp", "127.0.0.1", "0"});
    const auto target = plan(helper);
    EXPECT_TRUE(target.force_only());
    EXPECT_EQ(request_stop(*platform, target, StopMethod::Polite), StopRequest::NeedsForce);
    EXPECT_TRUE(helper.is_running());
}

#else

TEST_F(StopIntegration, ForceStopEndsAProcessThatIgnoresThePoliteOne) {
    const HelperProcess helper({"tcp", "127.0.0.1", "0", "--ignore-term"});
    const auto target = plan(helper);

    EXPECT_EQ(request_stop(*platform, target, StopMethod::Polite), StopRequest::Sent);
    EXPECT_FALSE(wait_for_exit(*platform, target, std::chrono::milliseconds(300)));
    EXPECT_EQ(request_stop(*platform, target, StopMethod::Force), StopRequest::Sent);
    EXPECT_TRUE(wait_for_exit(*platform, target));
}

#endif

TEST_F(StopIntegration, RefusesItself) {
    EXPECT_EQ(std::get<StopRefusal>(prepare_stop(*platform, platform->own_pid())),
              StopRefusal::Itself);
}

TEST_F(StopIntegration, NeverOpensAPidThatMeansAGroupOfProcesses) {
    EXPECT_FALSE(platform->open_process(0).ok());
    EXPECT_FALSE(platform->open_process(std::numeric_limits<Pid>::max()).ok());
}

}  // namespace
}  // namespace portformance
