#include <dirent.h>
#include <unistd.h>

#include <cerrno>
#include <charconv>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "platform/linux/proc_net.hpp"
#include "platform/platform.hpp"

namespace portformance {
namespace {

// The kernel cuts process names to this many characters.
constexpr std::size_t kMaxCommLength = 15;

Problem problem_from_errno(int error) {
    switch (error) {
        case EACCES:
        case EPERM: return Problem::PermissionDenied;
        case ENOENT:
        case ESRCH: return Problem::ProcessExited;
        default: return Problem::Unavailable;
    }
}

struct CloseDirectory {
    void operator()(DIR* directory) const { closedir(directory); }
};
using Directory = std::unique_ptr<DIR, CloseDirectory>;

template <typename T>
std::optional<T> parse_decimal(std::string_view text) {
    T value{};
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
    return value;
}

std::string proc_path(Pid pid, std::string_view file) {
    return "/proc/" + std::to_string(pid) + "/" + std::string(file);
}

Result<std::string> read_file(const std::string& path) {
    errno = 0;
    std::ifstream file(path, std::ios::binary);
    if (!file) return problem_from_errno(errno);
    std::string content{std::istreambuf_iterator<char>(file), {}};
    // Reading fails instead of opening when the process exits in between.
    if (file.bad()) return problem_from_errno(errno);
    return content;
}

// The inode in a link such as "socket:[12345]", if it is a socket.
std::optional<std::uint64_t> socket_inode(std::string_view link) {
    constexpr std::string_view prefix = "socket:[";
    if (!link.starts_with(prefix) || !link.ends_with(']')) return std::nullopt;
    link.remove_prefix(prefix.size());
    link.remove_suffix(1);
    return parse_decimal<std::uint64_t>(link);
}

struct SocketOwners {
    std::unordered_map<std::uint64_t, std::vector<Pid>> by_inode;
    // Set when some process could not be searched, so an unmatched socket may
    // belong to it.
    bool some_denied = false;
};

void add_sockets_of(Pid pid, SocketOwners& owners) {
    const Directory directory(opendir(proc_path(pid, "fd").c_str()));
    if (!directory) {
        if (problem_from_errno(errno) == Problem::PermissionDenied) owners.some_denied = true;
        return;
    }
    while (const dirent* entry = readdir(directory.get())) {
        if (entry->d_name[0] == '.') continue;
        char link[64];
        const auto length =
            readlinkat(dirfd(directory.get()), entry->d_name, link, sizeof link);
        if (length < 0) {
            if (problem_from_errno(errno) == Problem::PermissionDenied) owners.some_denied = true;
            continue;
        }
        const auto inode = socket_inode({link, static_cast<std::size_t>(length)});
        if (!inode) continue;
        // One process can hold the same socket through several descriptors.
        auto& pids = owners.by_inode[*inode];
        if (pids.empty() || pids.back() != pid) pids.push_back(pid);
    }
}

Result<SocketOwners> find_socket_owners() {
    const Directory directory(opendir("/proc"));
    if (!directory) return Problem::Unavailable;
    SocketOwners owners;
    while (const dirent* entry = readdir(directory.get())) {
        if (const auto pid = parse_decimal<Pid>(entry->d_name)) add_sockets_of(*pid, owners);
    }
    return owners;
}

class LinuxPlatform final : public Platform {
public:
    Result<std::vector<Socket>> list_sockets() override {
        struct Found {
            Protocol protocol;
            linux_proc::NetEntry entry;
        };
        struct Table {
            const char* path;
            Protocol protocol;
        };
        constexpr Table tables[] = {
            {"/proc/net/tcp", Protocol::Tcp},
            {"/proc/net/tcp6", Protocol::Tcp},
            {"/proc/net/udp", Protocol::Udp},
            {"/proc/net/udp6", Protocol::Udp},
        };

        std::vector<Found> found;
        for (const auto& table : tables) {
            errno = 0;
            std::ifstream file(table.path);
            if (!file) {
                // The IPv6 tables do not exist when IPv6 is turned off.
                if (errno == ENOENT && std::string_view(table.path).ends_with('6')) continue;
                return errno == EACCES || errno == EPERM ? Problem::PermissionDenied
                                                         : Problem::Unavailable;
            }
            for (auto& entry : linux_proc::parse_net_table(file, table.protocol)) {
                found.push_back({table.protocol, std::move(entry)});
            }
            if (file.bad()) return Problem::Unavailable;
        }

        const auto owners = find_socket_owners();
        if (!owners) return owners.problem();

        std::vector<Socket> sockets;
        sockets.reserve(found.size());
        for (auto& [protocol, entry] : found) {
            const auto match = owners.value().by_inode.find(entry.inode);
            Result<std::vector<Pid>> pids = Problem::Unavailable;
            if (match != owners.value().by_inode.end()) {
                pids = match->second;
            } else if (owners.value().some_denied) {
                pids = Problem::PermissionDenied;
            }
            sockets.push_back({protocol, std::move(entry.address), entry.port, std::move(pids)});
        }
        return sockets;
    }

    Result<std::string> process_name(Pid pid) override {
        const auto comm = read_file(proc_path(pid, "comm"));
        if (!comm) return comm.problem();
        std::string name = comm.value();
        if (name.ends_with('\n')) name.pop_back();
        if (name.empty()) return Problem::Unavailable;
        if (name.size() < kMaxCommLength) return name;

        // The name may be cut short. The command line often has all of it.
        const auto command = read_file(proc_path(pid, "cmdline"));
        if (!command) return name;
        std::string_view program = command.value();
        program = program.substr(0, program.find('\0'));
        program = program.substr(program.rfind('/') + 1);
        return program.starts_with(name) ? std::string(program) : name;
    }

    // Milestone 1.3 fills this in, together with the inspect command.
    Result<ProcessInfo> process_info(Pid) override { return Problem::Unavailable; }
};

}  // namespace

std::unique_ptr<Platform> make_platform() { return std::make_unique<LinuxPlatform>(); }

}  // namespace portformance
