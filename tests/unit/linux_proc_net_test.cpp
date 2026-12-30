#include "platform/linux/proc_net.hpp"

#include <bit>
#include <sstream>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace portformance::linux_proc {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;

constexpr const char* kTitles =
    "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout "
    "inode\n";

std::vector<NetEntry> parse(const std::string& lines, Protocol protocol) {
    std::istringstream input(kTitles + lines);
    return parse_net_table(input, protocol);
}

class ProcNet : public ::testing::Test {
protected:
    void SetUp() override {
        // The samples were captured on a little-endian machine.
        if (std::endian::native != std::endian::little) GTEST_SKIP();
    }
};

TEST_F(ProcNet, ReadsListeningTcpAndSkipsConnections) {
    EXPECT_THAT(
        parse("   0: 0100007F:0FA0 00000000:0000 0A 00000000:00000000 00:00000000 00000000  1000 "
              "       0 12345 1 0000000000000000 100 0 0 10 0\n"
              "   1: 0100007F:0FA0 0100007F:D431 01 00000000:00000000 00:00000000 00000000  1000 "
              "       0 12346 1 0000000000000000 20 4 30 10 -1\n",
              Protocol::Tcp),
        ElementsAre(NetEntry{"127.0.0.1", 4000, 12345}));
}

TEST_F(ProcNet, ReadsIpv6) {
    EXPECT_THAT(
        parse("   0: 00000000000000000000000001000000:1538 00000000000000000000000000000000:0000 "
              "0A 00000000:00000000 00:00000000 00000000    70        0 777 1 0 100 0 0 10 0\n"
              "   1: B80D0120000000000000000001000000:0050 00000000000000000000000000000000:0000 "
              "0A 00000000:00000000 00:00000000 00000000    70        0 778 1 0 100 0 0 10 0\n",
              Protocol::Tcp),
        ElementsAre(NetEntry{"::1", 5432, 777}, NetEntry{"2001:db8::1", 80, 778}));
}

TEST_F(ProcNet, ReadsBoundUdpInAnyState) {
    EXPECT_THAT(
        parse("  10: 00000000:14E9 00000000:0000 07 00000000:00000000 00:00000000 00000000   107 "
              "       0 555 2 0000000000000000 0\n"
              "  11: 0100007F:0035 0100007F:1000 01 00000000:00000000 00:00000000 00000000   107 "
              "       0 556 2 0000000000000000 0\n",
              Protocol::Udp),
        ElementsAre(NetEntry{"0.0.0.0", 5353, 555}, NetEntry{"127.0.0.1", 53, 556}));
}

TEST_F(ProcNet, SkipsDamagedLines) {
    EXPECT_THAT(parse("\n   0: nonsense\n   0: XYZ:0FA0 0:0 0A 0:0 0:0 0 0 0 1\n", Protocol::Tcp),
                IsEmpty());
}

}  // namespace
}  // namespace portformance::linux_proc
