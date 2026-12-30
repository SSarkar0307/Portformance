#include <arpa/inet.h>
#include <libproc.h>
#include <netinet/in.h>
#include <netinet/in_pcb.h>
#include <netinet/tcp_var.h>
#include <signal.h>
#include <sys/proc.h>
#include <sys/proc_info.h>
#include <sys/sysctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "platform/macos/parsing.hpp"
#include "platform/platform.hpp"

namespace portformance {
namespace {

Problem problem_from_errno(int error) {
    switch (error) {
        case EACCES:
        case EPERM: return Problem::PermissionDenied;
        case ESRCH: return Problem::ProcessExited;
        default: return Problem::Unavailable;
    }
}

Result<std::string> as_field(std::string text) {
    if (text.empty()) return Problem::Unavailable;
    return text;
}

// ---- Processes ----

// The kernel's record of a process, which every user can read.
Result<kinfo_proc> read_record(Pid pid) {
    int query[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, static_cast<int>(pid)};
    kinfo_proc record{};
    std::size_t size = sizeof record;
    if (sysctl(query, 4, &record, &size, nullptr, 0) != 0) return problem_from_errno(errno);
    // An unknown PID is not an error. The answer is just empty.
    if (size < sizeof record) return Problem::ProcessExited;
    // Only the record is left, for the parent to read.
    if (record.kp_proc.p_stat == SZOMB) return Problem::ProcessExited;
    return record;
}

StartTime start_time_of(const kinfo_proc& record) {
    const timeval& start = record.kp_proc.p_starttime;
    const auto since_epoch =
        std::chrono::seconds(start.tv_sec) + std::chrono::microseconds(start.tv_usec);
    return {static_cast<std::uint64_t>(since_epoch.count()),
            std::chrono::system_clock::time_point(since_epoch)};
}

Result<std::string> read_executable(Pid pid) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    const int length = proc_pidpath(static_cast<int>(pid), path, sizeof path);
    if (length <= 0) return problem_from_errno(errno);
    return std::string(path, static_cast<std::size_t>(length));
}

// Takes the name from the executable, because the kernel cuts its own copy to
// 16 characters.
Result<std::string> name_from(const Result<std::string>& executable, const kinfo_proc& record) {
    if (executable) {
        return as_field(executable.value().substr(executable.value().rfind('/') + 1));
    }
    const char* name = record.kp_proc.p_comm;
    return as_field(std::string(name, strnlen(name, sizeof record.kp_proc.p_comm)));
}

Result<std::string> read_working_directory(Pid pid) {
    proc_vnodepathinfo paths{};
    if (proc_pidinfo(static_cast<int>(pid), PROC_PIDVNODEPATHINFO, 0, &paths, sizeof paths) <= 0) {
        return problem_from_errno(errno);
    }
    // The headers declare the path as an array of arrays.
    const char* path = reinterpret_cast<const char*>(paths.pvi_cdir.vip_path);
    return as_field(std::string(path, strnlen(path, sizeof paths.pvi_cdir.vip_path)));
}

Result<std::string> read_command_line(Pid pid, const kinfo_proc& record) {
    int limit_query[] = {CTL_KERN, KERN_ARGMAX};
    int limit = 0;
    std::size_t size = sizeof limit;
    if (sysctl(limit_query, 2, &limit, &size, nullptr, 0) != 0 || limit <= 0) {
        return Problem::Unavailable;
    }

    int query[] = {CTL_KERN, KERN_PROCARGS2, static_cast<int>(pid)};
    std::string content(static_cast<std::size_t>(limit), '\0');
    size = content.size();
    if (sysctl(query, 3, content.data(), &size, nullptr, 0) != 0) {
        // Another user's process gives the same error as one without arguments.
        const uid_t user = geteuid();
        if (errno == EINVAL && user != 0 && user != record.kp_eproc.e_ucred.cr_uid) {
            return Problem::PermissionDenied;
        }
        return problem_from_errno(errno);
    }
    return as_field(macos::parse_arguments(std::string_view(content).substr(0, size)));
}

// ---- Sockets ----

struct Found {
    Protocol protocol;
    std::string address;
    std::uint16_t port;
    // Unique among the sockets of one protocol. libproc reports the same number.
    std::uint64_t id;
};

Result<std::string> read_table(const char* name) {
    // The table can grow between asking for its size and reading it.
    for (int attempt = 0; attempt < 10; ++attempt) {
        std::size_t size = 0;
        if (sysctlbyname(name, nullptr, &size, nullptr, 0) != 0) return problem_from_errno(errno);
        size += size / 4 + 4096;
        std::string table(size, '\0');
        if (sysctlbyname(name, table.data(), &size, nullptr, 0) == 0) {
            table.resize(size);
            return table;
        }
        if (errno != ENOMEM) return problem_from_errno(errno);
    }
    return Problem::Unavailable;
}

std::string local_address(const xinpcb64& socket) {
    // A socket that accepts both kinds is shown as IPv6.
    if (socket.inp_vflag & INP_IPV6) {
        std::array<unsigned char, 16> bytes;
        std::memcpy(bytes.data(), &socket.inp_dependladdr.inp6_local, bytes.size());
        return macos::format_ipv6(bytes);
    }
    const in_addr address = socket.inp_dependladdr.inp46_local.ia46_addr4;
    char text[INET_ADDRSTRLEN];
    return inet_ntop(AF_INET, &address, text, sizeof text) ? text : "";
}

// Adds the listening TCP or bound UDP sockets of the whole system.
std::optional<Problem> add_sockets(Protocol protocol, std::vector<Found>& found) {
    const bool tcp = protocol == Protocol::Tcp;
    const auto table =
        read_table(tcp ? "net.inet.tcp.pcblist64" : "net.inet.udp.pcblist64");
    if (!table) return table.problem();

    // Every record starts with its own length. The first and the last one are
    // headers, which are smaller than the sockets between them.
    std::string_view rest = table.value();
    const std::size_t record_size = tcp ? sizeof(xtcpcb64) : sizeof(xinpcb64);
    bool first = true;
    while (rest.size() >= sizeof(std::uint32_t)) {
        std::uint32_t length = 0;
        std::memcpy(&length, rest.data(), sizeof length);
        if (length == 0 || length > rest.size()) break;
        const auto record = rest.substr(0, length);
        rest.remove_prefix(length);
        if (std::exchange(first, false)) continue;
        if (length <= sizeof(xinpgen)) return {};
        // A different layout must not be shown as wrong ports.
        if (length < record_size) return Problem::Unavailable;

        xinpcb64 socket;
        if (tcp) {
            xtcpcb64 connection;
            std::memcpy(&connection, record.data(), sizeof connection);
            if (connection.t_state != TSI_S_LISTEN) continue;
            socket = connection.xt_inpcb;
        } else {
            std::memcpy(&socket, record.data(), sizeof socket);
        }
        const std::uint16_t port = ntohs(socket.inp_lport);
        if (port == 0) continue;
        found.push_back({protocol, local_address(socket), port, socket.inp_gencnt});
    }
    return {};
}

struct SocketOwners {
    std::map<std::pair<Protocol, std::uint64_t>, std::vector<Pid>> by_socket;
    // Set when some process could not be searched, so an unmatched socket may
    // belong to it.
    bool some_denied = false;
};

void add_sockets_of(int pid, SocketOwners& owners) {
    // A process without open files also gives 0, but sets no error.
    errno = 0;
    int size = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0);
    std::vector<proc_fdinfo> files;
    if (size > 0) {
        // Leaves room for files that are opened in between.
        files.resize(static_cast<std::size_t>(size) / sizeof(proc_fdinfo) + 32);
        size = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, files.data(),
                            static_cast<int>(files.size() * sizeof(proc_fdinfo)));
    }
    if (size <= 0) {
        if (problem_from_errno(errno) == Problem::PermissionDenied) owners.some_denied = true;
        return;
    }
    files.resize(static_cast<std::size_t>(size) / sizeof(proc_fdinfo));

    for (const auto& file : files) {
        if (file.proc_fdtype != PROX_FDTYPE_SOCKET) continue;
        socket_fdinfo info{};
        if (proc_pidfdinfo(pid, file.proc_fd, PROC_PIDFDSOCKETINFO, &info, sizeof info) <
            static_cast<int>(sizeof info)) {
            continue;
        }
        const auto& socket = info.psi;
        std::pair<Protocol, std::uint64_t> key;
        if (socket.soi_kind == SOCKINFO_TCP) {
            key = {Protocol::Tcp, socket.soi_proto.pri_tcp.tcpsi_ini.insi_gencnt};
        } else if (socket.soi_kind == SOCKINFO_IN && socket.soi_protocol == IPPROTO_UDP) {
            key = {Protocol::Udp, socket.soi_proto.pri_in.insi_gencnt};
        } else {
            continue;
        }
        // One process can hold the same socket through several descriptors.
        auto& pids = owners.by_socket[key];
        if (pids.empty() || pids.back() != static_cast<Pid>(pid)) {
            pids.push_back(static_cast<Pid>(pid));
        }
    }
}

Result<SocketOwners> find_socket_owners() {
    const int count = proc_listallpids(nullptr, 0);
    if (count <= 0) return Problem::Unavailable;
    std::vector<int> pids(static_cast<std::size_t>(count) + 128);
    const int listed =
        proc_listallpids(pids.data(), static_cast<int>(pids.size() * sizeof(int)));
    if (listed <= 0) return Problem::Unavailable;
    pids.resize(std::min(pids.size(), static_cast<std::size_t>(listed)));

    SocketOwners owners;
    for (const int pid : pids) {
        if (pid > 0) add_sockets_of(pid, owners);
    }
    return owners;
}

class MacProcess final : public ProcessHandle {
public:
    explicit MacProcess(Pid pid) : pid_(pid) {}

    Result<StartTime> start_time() override {
        const auto record = read_record(pid_);
        if (!record) return record.problem();
        return start_time_of(record.value());
    }

    // macOS can only name a process by its PID, so a very small gap remains
    // between the check and the stop. It gives out PIDs in order, so one would
    // have to go through all the others in that time to be reused.
    std::optional<Problem> stop(StopMethod method) override {
        const int signal = method == StopMethod::Force ? SIGKILL : SIGTERM;
        if (kill(static_cast<pid_t>(pid_), signal) == 0) return {};
        return problem_from_errno(errno);
    }

private:
    Pid pid_;
};

class MacPlatform final : public Platform {
public:
    Result<std::vector<Socket>> list_sockets() override {
        std::vector<Found> found;
        for (const auto protocol : {Protocol::Tcp, Protocol::Udp}) {
            if (const auto problem = add_sockets(protocol, found)) return *problem;
        }
        const auto owners = find_socket_owners();
        if (!owners) return owners.problem();

        std::vector<Socket> sockets;
        sockets.reserve(found.size());
        for (auto& [protocol, address, port, id] : found) {
            const auto match = owners.value().by_socket.find({protocol, id});
            Result<std::vector<Pid>> pids = Problem::Unavailable;
            if (match != owners.value().by_socket.end()) {
                pids = match->second;
            } else if (owners.value().some_denied) {
                pids = Problem::PermissionDenied;
            }
            sockets.push_back({protocol, std::move(address), port, std::move(pids)});
        }
        return sockets;
    }

    Result<std::string> process_name(Pid pid) override {
        const auto record = read_record(pid);
        if (!record) return record.problem();
        return name_from(read_executable(pid), record.value());
    }

    Result<ProcessInfo> process_info(Pid pid) override {
        const auto record = read_record(pid);
        if (!record) return record.problem();
        const auto parent = record.value().kp_eproc.e_ppid;
        const auto start = start_time_of(record.value());
        const auto executable = read_executable(pid);
        ProcessInfo info{
            pid,
            name_from(executable, record.value()),
            executable,
            read_command_line(pid, record.value()),
            parent <= 0 ? Result<Pid>(Problem::Unavailable)
                        : Result<Pid>(static_cast<Pid>(parent)),
            read_working_directory(pid),
            start,
        };

        // If the PID was reused while reading, the fields describe two
        // different processes.
        const auto after = read_record(pid);
        if (!after) return after.problem();
        if (start_time_of(after.value()) != start) return Problem::ProcessExited;
        return info;
    }

    Pid own_pid() override { return static_cast<Pid>(getpid()); }

    bool is_system_process(const ProcessInfo& info) override {
        return macos::is_core_process(info);
    }

    bool can_stop_politely() override { return true; }

    Result<std::unique_ptr<ProcessHandle>> open_process(Pid pid) override {
        // kill() gives 0 and negative numbers a special meaning: they reach
        // whole groups of processes.
        if (pid == 0 || pid > static_cast<Pid>(std::numeric_limits<pid_t>::max())) {
            return Problem::ProcessExited;
        }
        const auto record = read_record(pid);
        if (!record) return record.problem();
        return std::unique_ptr<ProcessHandle>(std::make_unique<MacProcess>(pid));
    }
};

}  // namespace

std::unique_ptr<Platform> make_platform() { return std::make_unique<MacPlatform>(); }

}  // namespace portformance
