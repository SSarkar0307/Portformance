#include "core/ports.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "fake_platform.hpp"

namespace portformance {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;

using Pids = std::vector<Pid>;

class ListPorts : public ::testing::Test {
protected:
    testing::FakePlatform platform;

    void SetUp() override {
        platform.add_process(9132, "node");
        platform.add_process(8214, "next-server");
        platform.add_process(1450, "Postgres");
        platform.sockets = std::vector<Socket>{
            {Protocol::Tcp, "127.0.0.1", 5432, Pids{1450}},
            {Protocol::Udp, "0.0.0.0", 4000, Pids{8214}},
            {Protocol::Tcp, "127.0.0.1", 4000, Pids{9132}},
            {Protocol::Tcp, "0.0.0.0", 22, Problem::PermissionDenied},
        };
    }

    std::vector<PortEntry> list(const PortFilter& filter = {}) {
        return list_ports(platform, filter).value();
    }
};

const PortEntry kSsh{Protocol::Tcp, "0.0.0.0", 22, Problem::PermissionDenied,
                     Problem::PermissionDenied};
const PortEntry kNode{Protocol::Tcp, "127.0.0.1", 4000, Pid{9132}, std::string("node")};
const PortEntry kNext{Protocol::Udp, "0.0.0.0", 4000, Pid{8214}, std::string("next-server")};
const PortEntry kPostgres{Protocol::Tcp, "127.0.0.1", 5432, Pid{1450}, std::string("Postgres")};

TEST_F(ListPorts, MatchesOwnersAndSortsByPort) {
    EXPECT_THAT(list(), ElementsAre(kSsh, kNode, kNext, kPostgres));
}

TEST_F(ListPorts, FiltersByPort) {
    EXPECT_THAT(list({.port = 4000, .pid = {}, .name = {}, .protocol = {}}),
                ElementsAre(kNode, kNext));
}

TEST_F(ListPorts, FiltersByPid) {
    EXPECT_THAT(list({.port = {}, .pid = 1450, .name = {}, .protocol = {}}),
                ElementsAre(kPostgres));
}

TEST_F(ListPorts, FiltersByPartOfTheNameIgnoringCase) {
    EXPECT_THAT(list({.port = {}, .pid = {}, .name = "GRES", .protocol = {}}),
                ElementsAre(kPostgres));
}

TEST_F(ListPorts, FiltersByProtocol) {
    EXPECT_THAT(list({.port = {}, .pid = {}, .name = {}, .protocol = Protocol::Udp}),
                ElementsAre(kNext));
}

TEST_F(ListPorts, CombinesFilters) {
    EXPECT_THAT(list({.port = 4000, .pid = {}, .name = "node", .protocol = Protocol::Udp}),
                IsEmpty());
}

TEST_F(ListPorts, KeepsUnreadableOwnerWhenFilteringByPort) {
    EXPECT_THAT(list({.port = 22, .pid = {}, .name = {}, .protocol = {}}), ElementsAre(kSsh));
}

TEST_F(ListPorts, ListsEveryProcessSharingASocketAndLooksUpEachNameOnce) {
    platform.sockets = std::vector<Socket>{
        {Protocol::Tcp, "0.0.0.0", 80, Pids{9132, 8214}},
        {Protocol::Tcp, "0.0.0.0", 443, Pids{8214, 9132}},
    };
    const auto entries = list();
    ASSERT_EQ(entries.size(), 4u);
    EXPECT_EQ(entries[0].pid, Result<Pid>(8214));
    EXPECT_EQ(entries[1].pid, Result<Pid>(9132));
    EXPECT_EQ(platform.name_lookups, 2);
}

TEST_F(ListPorts, KeepsSamePortAtDifferentAddresses) {
    platform.sockets = std::vector<Socket>{
        {Protocol::Tcp, "127.0.0.2", 80, Pids{8214}},
        {Protocol::Tcp, "127.0.0.1", 80, Pids{9132}},
    };
    const auto entries = list();
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].address, "127.0.0.1");
    EXPECT_EQ(entries[0].pid, Result<Pid>(9132));
    EXPECT_EQ(entries[1].address, "127.0.0.2");
    EXPECT_EQ(entries[1].pid, Result<Pid>(8214));
}

TEST_F(ListPorts, CollapsesIdenticalEntries) {
    platform.sockets = std::vector<Socket>{
        {Protocol::Udp, "0.0.0.0", 5353, Pids{9132}},
        {Protocol::Udp, "0.0.0.0", 5353, Pids{9132}},
    };
    EXPECT_EQ(list().size(), 1u);
}

TEST_F(ListPorts, MarksASocketWithNoOwnerAsUnavailable) {
    platform.sockets = std::vector<Socket>{{Protocol::Tcp, "0.0.0.0", 80, Pids{}}};
    const auto entries = list();
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].pid, Result<Pid>(Problem::Unavailable));
}

TEST_F(ListPorts, KeepsAPortWhoseProcessExitedDuringTheLookup) {
    platform.processes.erase(1450);
    const auto entries = list({.port = 5432, .pid = {}, .name = {}, .protocol = {}});
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].pid, Result<Pid>(1450));
    EXPECT_EQ(entries[0].process_name, Result<std::string>(Problem::ProcessExited));
}

TEST_F(ListPorts, ReportsAFailedPortLookup) {
    platform.sockets = Problem::PermissionDenied;
    const auto result = list_ports(platform);
    ASSERT_FALSE(result.ok());
    EXPECT_EQ(result.problem(), Problem::PermissionDenied);
}

}  // namespace
}  // namespace portformance
