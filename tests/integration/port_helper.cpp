// Opens one port, prints its number, and waits until standard input closes.
// That happens when the test ends for any reason, so no helper is left behind.
//
// Usage: port_helper tcp|udp ADDRESS PORT [--reuse-port] [--private]
//                                    [--ignore-term]

#include <arpa/inet.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace {

[[noreturn]] void fail(const char* what) {
    std::perror(what);
    std::exit(1);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    const bool tcp = std::string_view(argv[1]) == "tcp";
    const bool ipv6 = std::strchr(argv[2], ':') != nullptr;
    const auto port = htons(static_cast<unsigned short>(std::atoi(argv[3])));

    const int fd = socket(ipv6 ? AF_INET6 : AF_INET, tcp ? SOCK_STREAM : SOCK_DGRAM, 0);
    if (fd < 0) fail("socket");

    for (int i = 4; i < argc; ++i) {
        const std::string_view option = argv[i];
        if (option == "--reuse-port") {
            const int on = 1;
            if (setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof on) != 0) fail("setsockopt");
        } else if (option == "--private") {
            // Hides this process from others of the same user, like a process
            // that belongs to somebody else.
            if (prctl(PR_SET_DUMPABLE, 0) != 0) fail("prctl");
        } else if (option == "--ignore-term") {
            if (std::signal(SIGTERM, SIG_IGN) == SIG_ERR) fail("signal");
        } else {
            return 2;
        }
    }

    sockaddr_storage address{};
    socklen_t size = 0;
    if (ipv6) {
        auto& in = reinterpret_cast<sockaddr_in6&>(address);
        in.sin6_family = AF_INET6;
        in.sin6_port = port;
        if (inet_pton(AF_INET6, argv[2], &in.sin6_addr) != 1) return 2;
        size = sizeof in;
    } else {
        auto& in = reinterpret_cast<sockaddr_in&>(address);
        in.sin_family = AF_INET;
        in.sin_port = port;
        if (inet_pton(AF_INET, argv[2], &in.sin_addr) != 1) return 2;
        size = sizeof in;
    }
    if (bind(fd, reinterpret_cast<sockaddr*>(&address), size) != 0) fail("bind");
    if (tcp && listen(fd, 1) != 0) fail("listen");
    if (getsockname(fd, reinterpret_cast<sockaddr*>(&address), &size) != 0) fail("getsockname");

    // The port is at the same position in both address types.
    std::printf("%d\n", ntohs(reinterpret_cast<sockaddr_in&>(address).sin_port));
    std::fflush(stdout);

    char byte;
    while (read(STDIN_FILENO, &byte, 1) > 0) {
    }
    return 0;
}
