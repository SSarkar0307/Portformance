#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <charconv>
#include <chrono>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "platform/command_line.hpp"
#include "platform/linux/proc_net.hpp"
#include "platform/linux/proc_pid.hpp"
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

// Not a file stream, because that throws when the process exits between opening
// and reading.
Result<std::string> read_file(const std::string& path) {
    const int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return problem_from_errno(errno);
    std::string content;
    char buffer[4096];
    ssize_t count = 0;
    while ((count = read(file, buffer, sizeof buffer)) > 0) {
        content.append(buffer, static_cast<std::size_t>(count));
    }
    const int error = errno;
    close(file);
    if (count < 0) return problem_from_errno(error);
    return content;
}

Result<std::string> read_link(const std::string& path) {
    std::string target(256, '\0');
    while (true) {
        const auto length = readlink(path.c_str(), target.data(), target.size());
        if (length < 0) return problem_from_errno(errno);
        // A full buffer may mean that the target was cut short.
        if (static_cast<std::size_t>(length) < target.size()) {
            target.resize(static_cast<std::size_t>(length));
            return target;
        }
        target.resize(target.size() * 2);
    }
}

Result<linux_proc::Stat> read_stat(Pid pid) {
    const auto content = read_file(proc_path(pid, "stat"));
    if (!content) return content.problem();
    const auto stat = linux_proc::parse_stat(content.value());
    if (!stat) return Problem::Unavailable;
    return *stat;
}

// The process is known to exist, so a missing file means that this process has
// no such value. Kernel threads have no executable, for example.
Result<std::string> as_field(Result<std::string> field) {
    if (!field && field.problem() == Problem::ProcessExited) return Problem::Unavailable;
    if (field && field.value().empty()) return Problem::Unavailable;
    return field;
}

Result<StartTime> start_time_from_ticks(std::uint64_t ticks) {
    const long ticks_per_second = sysconf(_SC_CLK_TCK);
    std::ifstream file("/proc/stat");
    std::string key;
    while (file >> key) {
        std::int64_t boot_seconds = 0;
        if (key == "btime" && file >> boot_seconds && ticks_per_second > 0) {
            const auto since_boot = std::chrono::milliseconds(
                ticks * 1000 / static_cast<std::uint64_t>(ticks_per_second));
            return StartTime{ticks, std::chrono::system_clock::time_point(
                                        std::chrono::seconds(boot_seconds) + since_boot)};
        }
        std::getline(file, key);
    }
    return Problem::Unavailable;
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

class LinuxProcess final : public ProcessHandle {
public:
    LinuxProcess(Pid pid, int pidfd) : pid_(pid), pidfd_(pidfd) {}
    ~LinuxProcess() override {
        if (pidfd_ >= 0) close(pidfd_);
    }
    LinuxProcess(const LinuxProcess&) = delete;
    LinuxProcess& operator=(const LinuxProcess&) = delete;

    Result<StartTime> start_time() override {
        const auto stat = read_stat(pid_);
        if (!stat) return stat.problem();
        if (stat.value().exited) return Problem::ProcessExited;
        return start_time_from_ticks(stat.value().start_ticks);
    }

    std::optional<Problem> stop(StopMethod method) override {
        const int signal = method == StopMethod::Force ? SIGKILL : SIGTERM;
#ifdef SYS_pidfd_send_signal
        if (pidfd_ >= 0) {
            if (syscall(SYS_pidfd_send_signal, pidfd_, signal, nullptr, 0) == 0) return {};
            return problem_from_errno(errno);
        }
#endif
        if (kill(static_cast<pid_t>(pid_), signal) == 0) return {};
        return problem_from_errno(errno);
    }

private:
    Pid pid_;
    // Stays tied to one process. -1 before Linux 5.3, where the PID is used and
    // a very small gap remains between the check and the stop.
    int pidfd_;
};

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

    Result<ProcessInfo> process_info(Pid pid) override {
        const auto stat = read_stat(pid);
        if (!stat) return stat.problem();

        auto command_line = read_file(proc_path(pid, "cmdline"));
        if (command_line) {
            command_line = join_command_line(command_line.value());
        }
        const Pid parent = stat.value().parent_pid;
        ProcessInfo info{
            pid,
            as_field(process_name(pid)),
            as_field(read_link(proc_path(pid, "exe"))),
            as_field(std::move(command_line)),
            parent == 0 ? Result<Pid>(Problem::Unavailable) : Result<Pid>(parent),
            as_field(read_link(proc_path(pid, "cwd"))),
            start_time_from_ticks(stat.value().start_ticks),
        };

        // If the PID was reused while reading, the fields describe two
        // different processes.
        const auto after = read_stat(pid);
        if (!after) return after.problem();
        if (after.value().start_ticks != stat.value().start_ticks) return Problem::ProcessExited;
        return info;
    }

    Pid own_pid() override { return static_cast<Pid>(getpid()); }

    bool is_system_process(const ProcessInfo& info) override {
        return linux_proc::is_core_process(info);
    }

    bool can_stop_politely() override { return true; }

    Result<std::unique_ptr<ProcessHandle>> open_process(Pid pid) override {
        // kill() gives 0 and negative numbers a special meaning: they reach
        // whole groups of processes.
        if (pid == 0 || pid > static_cast<Pid>(std::numeric_limits<pid_t>::max())) {
            return Problem::ProcessExited;
        }
        int pidfd = -1;
#ifdef SYS_pidfd_open
        pidfd = static_cast<int>(syscall(SYS_pidfd_open, static_cast<pid_t>(pid), 0));
        if (pidfd < 0 && errno == ESRCH) return Problem::ProcessExited;
#endif
        return std::unique_ptr<ProcessHandle>(std::make_unique<LinuxProcess>(pid, pidfd));
    }
};

}  // namespace

std::unique_ptr<Platform> make_platform() { return std::make_unique<LinuxPlatform>(); }

}  // namespace portformance
