#include "tui/port_list.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace portformance::tui {
namespace {

using ::testing::ElementsAre;

PortEntry entry(std::uint16_t port, Pid pid, std::string name, std::string address = "0.0.0.0") {
    return {Protocol::Tcp, std::move(address), port, pid, std::move(name)};
}

std::vector<int> ports(const PortList& list) {
    std::vector<int> result;
    for (const auto& item : list.visible()) result.push_back(item.port);
    return result;
}

class PortListTest : public ::testing::Test {
protected:
    PortList list;

    void SetUp() override {
        list.update({entry(3000, 10, "node"), entry(4000, 20, "Nginx"), entry(5000, 30, "db")});
    }
};

TEST_F(PortListTest, KeepsTheSameProcessSelected) {
    list.move(1);
    list.update({entry(1000, 5, "new"), entry(3000, 10, "node"), entry(4000, 20, "Nginx")});
    EXPECT_EQ(list.selected()->pid, Result<Pid>(Pid{20}));
    EXPECT_EQ(list.selected_index(), 2u);
}

TEST_F(PortListTest, TellsProcessesOnTheSamePortApart) {
    list.update({entry(4000, 20, "a"), entry(4000, 21, "b")});
    list.move(1);
    list.update({entry(4000, 19, "c"), entry(4000, 20, "a"), entry(4000, 21, "b")});
    EXPECT_EQ(list.selected()->pid, Result<Pid>(Pid{21}));
}

TEST_F(PortListTest, FollowsAProcessToItsOtherPort) {
    list.move(1);
    list.update({entry(3000, 10, "node"), entry(5000, 30, "db"), entry(9000, 20, "Nginx")});
    EXPECT_EQ(list.selected()->port, 9000);
}

TEST_F(PortListTest, KeepsAPortWithoutAKnownOwnerSelected) {
    const PortEntry hidden{Protocol::Tcp, "::", 22, Problem::PermissionDenied,
                           Problem::PermissionDenied};
    list.update({hidden});
    list.update({entry(21, 1, "a"), hidden});
    EXPECT_EQ(list.selected()->port, 22);
}

TEST_F(PortListTest, StaysInPlaceWhenTheProcessIsGone) {
    list.move(1);
    list.update({entry(3000, 10, "node"), entry(5000, 30, "db")});
    EXPECT_EQ(list.selected()->port, 5000);
    list.update({entry(3000, 10, "node")});
    EXPECT_EQ(list.selected()->port, 3000);
    list.update({});
    EXPECT_EQ(list.selected(), nullptr);
}

TEST_F(PortListTest, MovingStopsAtTheEnds) {
    list.move(-1);
    EXPECT_EQ(list.selected_index(), 0u);
    list.move(100);
    EXPECT_EQ(list.selected_index(), 2u);
    list.update({});
    list.move(1);
    EXPECT_EQ(list.selected(), nullptr);
}

TEST_F(PortListTest, SearchesEveryColumn) {
    list.update({entry(3000, 41, "node", "127.0.0.1"), entry(4000, 20, "Nginx"),
                 {Protocol::Udp, "::1", 53, Problem::PermissionDenied, Problem::PermissionDenied}});
    const auto found = [&](std::string text) {
        list.set_search(std::move(text));
        return ports(list);
    };
    EXPECT_THAT(found("ngin"), ElementsAre(4000));
    EXPECT_THAT(found("300"), ElementsAre(3000));
    EXPECT_THAT(found("41"), ElementsAre(3000));
    EXPECT_THAT(found("udp"), ElementsAre(53));
    EXPECT_THAT(found("127.0"), ElementsAre(3000));
    EXPECT_THAT(found("denied"), ElementsAre(53));
    EXPECT_THAT(found("nothing"), ElementsAre());
    EXPECT_THAT(found(""), ElementsAre(3000, 4000, 53));
}

TEST_F(PortListTest, SearchKeepsTheSelectionWhenItStillMatches) {
    list.move(1);
    list.set_search("n");
    EXPECT_EQ(list.selected()->port, 4000);
    list.set_search("node");
    EXPECT_EQ(list.selected()->port, 3000);
}

TEST_F(PortListTest, SearchStaysOnAfterARefresh) {
    list.set_search("node");
    list.update({entry(1, 1, "x"), entry(2, 2, "node2"), entry(3000, 10, "node")});
    EXPECT_THAT(ports(list), ElementsAre(2, 3000));
    EXPECT_EQ(list.selected()->port, 3000);
    EXPECT_EQ(list.total(), 3u);
}

}  // namespace
}  // namespace portformance::tui
