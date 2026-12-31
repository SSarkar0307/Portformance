#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <iphlpapi.h>
#include <tlhelp32.h>
#include <winternl.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <mutex>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/text.hpp"
#include "platform/platform.hpp"

namespace portformance {
namespace {

Problem problem_from_error(DWORD error) {
    switch (error) {
        case ERROR_ACCESS_DENIED: return Problem::PermissionDenied;
        // What OpenProcess reports for a PID that does not exist.
        case ERROR_INVALID_PARAMETER: return Problem::ProcessExited;
        default: return Problem::Unavailable;
    }
}

struct CloseHandleDeleter {
    void operator()(HANDLE handle) const { CloseHandle(handle); }
};
using UniqueHandle = std::unique_ptr<void, CloseHandleDeleter>;

std::string to_utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    const int size =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), size, nullptr, nullptr);
    return result;
}

Result<std::string> as_field(std::string text) {
    if (text.empty()) return Problem::Unavailable;
    return text;
}

// ---- Processes ----

struct OpenedProcess {
    UniqueHandle handle;
    Problem problem = Problem::Unavailable;  // Only meaningful without a handle.
};

// While the handle is open, Windows does not give the PID to another process.
OpenedProcess open_handle(Pid pid, DWORD access) {
    // GetProcessId needs the right to query, whatever the handle is for.
    UniqueHandle handle(OpenProcess(access | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!handle) return {nullptr, problem_from_error(GetLastError())};
    // Windows ignores the lowest two bits of a PID, so 9133 opens process 9132.
    const DWORD actual = GetProcessId(handle.get());
    if (actual == 0) return {nullptr, problem_from_error(GetLastError())};
    if (actual != pid) return {nullptr, Problem::ProcessExited};
    return {std::move(handle)};
}

constexpr DWORD kReadAccess = PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE;

// A process object outlives its process while anyone holds a handle to it.
bool has_exited(HANDLE process) { return WaitForSingleObject(process, 0) == WAIT_OBJECT_0; }

Result<StartTime> read_start_time(HANDLE process) {
    FILETIME creation, exit, kernel, user;
    if (!GetProcessTimes(process, &creation, &exit, &kernel, &user)) {
        return problem_from_error(GetLastError());
    }
    // Counted in units of 100 nanoseconds since 1601.
    const std::uint64_t ticks =
        (static_cast<std::uint64_t>(creation.dwHighDateTime) << 32) | creation.dwLowDateTime;
    constexpr std::uint64_t kUnixEpoch = 116444736000000000ULL;
    if (ticks < kUnixEpoch) return Problem::Unavailable;
    const auto time = std::chrono::system_clock::time_point(
        std::chrono::duration_cast<std::chrono::system_clock::duration>(
            std::chrono::microseconds((ticks - kUnixEpoch) / 10)));
    return StartTime{ticks, time};
}

Result<std::string> read_executable(HANDLE process) {
    std::wstring path(32768, L'\0');
    DWORD size = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process, 0, path.data(), &size)) {
        return problem_from_error(GetLastError());
    }
    return as_field(to_utf8({path.data(), size}));
}

// ---- Details that need ntdll, because Win32 has no function for them ----

using QueryProcess = NTSTATUS(NTAPI*)(HANDLE, int, PVOID, ULONG, PULONG);

QueryProcess query_process() {
    static const auto function = [] {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        void* address =
            ntdll ? reinterpret_cast<void*>(GetProcAddress(ntdll, "NtQueryInformationProcess"))
                  : nullptr;
        return reinterpret_cast<QueryProcess>(address);
    }();
    return function;
}

constexpr int kBasicInformation = 0;
constexpr int kWow64Information = 26;
constexpr int kCommandLineInformation = 60;
constexpr NTSTATUS kStatusAccessDenied = static_cast<NTSTATUS>(0xC0000022L);

Result<std::string> read_command_line(HANDLE process) {
    const auto query = query_process();
    if (!query) return Problem::Unavailable;
    ULONG size = 0;
    query(process, kCommandLineInformation, nullptr, 0, &size);
    if (size < sizeof(UNICODE_STRING)) return Problem::Unavailable;

    // The answer is a UNICODE_STRING followed by the text that it points to.
    std::vector<std::uint64_t> buffer(size / sizeof(std::uint64_t) + 1);
    const NTSTATUS status = query(process, kCommandLineInformation, buffer.data(), size, &size);
    if (status == kStatusAccessDenied) return Problem::PermissionDenied;
    if (status < 0) return Problem::Unavailable;
    UNICODE_STRING text;
    std::memcpy(&text, buffer.data(), sizeof text);
    if (!text.Buffer) return Problem::Unavailable;
    return as_field(to_utf8({text.Buffer, text.Length / sizeof(wchar_t)}));
}

template <typename T>
bool read_memory(HANDLE process, std::uint64_t address, T& value) {
    SIZE_T read = 0;
    return ReadProcessMemory(process, reinterpret_cast<LPCVOID>(static_cast<ULONG_PTR>(address)),
                             &value, sizeof value, &read) &&
           read == sizeof value;
}

// The working directory is only stored in the memory of the process itself, in
// a structure whose layout has not changed since Windows Vista.
template <typename Pointer>
Result<std::string> read_directory_from(HANDLE process, std::uint64_t peb,
                                        std::uint64_t parameters_offset,
                                        std::uint64_t directory_offset) {
    struct {
        USHORT length;
        USHORT capacity;
        Pointer buffer;
    } text{};
    Pointer parameters{};
    if (!read_memory(process, peb + parameters_offset, parameters) ||
        !read_memory(process, parameters + directory_offset, text)) {
        return Problem::Unavailable;
    }

    std::wstring path(text.length / sizeof(wchar_t), L'\0');
    SIZE_T read = 0;
    if (path.empty() ||
        !ReadProcessMemory(process,
                           reinterpret_cast<LPCVOID>(static_cast<ULONG_PTR>(text.buffer)),
                           path.data(), path.size() * sizeof(wchar_t), &read) ||
        read != path.size() * sizeof(wchar_t)) {
        return Problem::Unavailable;
    }
    // Windows stores "C:\work\". Only a drive root needs the last backslash.
    if (path.size() > 3 && path.back() == L'\\') path.pop_back();
    return as_field(to_utf8(path));
}

Result<std::string> read_working_directory(Pid pid) {
    const auto query = query_process();
    if (!query || sizeof(void*) != 8) return Problem::Unavailable;
    const auto process = open_handle(pid, PROCESS_QUERY_INFORMATION | PROCESS_VM_READ);
    if (!process.handle) return process.problem;

    // A 32-bit process keeps its current values in a separate 32-bit structure.
    ULONG_PTR peb32 = 0;
    if (query(process.handle.get(), kWow64Information, &peb32, sizeof peb32, nullptr) >= 0 &&
        peb32 != 0) {
        return read_directory_from<std::uint32_t>(process.handle.get(), peb32, 0x10, 0x24);
    }
    PROCESS_BASIC_INFORMATION basic{};
    if (query(process.handle.get(), kBasicInformation, &basic, sizeof basic, nullptr) < 0 ||
        !basic.PebBaseAddress) {
        return Problem::Unavailable;
    }
    return read_directory_from<std::uint64_t>(
        process.handle.get(), reinterpret_cast<ULONG_PTR>(basic.PebBaseAddress), 0x20, 0x38);
}

// ---- The process list, which needs no permission for any process ----

struct ListedProcess {
    std::string name;
    Pid parent_pid;
};
using ProcessList = std::map<Pid, ListedProcess>;

ProcessList list_processes() {
    ProcessList processes;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return processes;
    const UniqueHandle closer(snapshot);

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry)) {
        processes[entry.th32ProcessID] = {to_utf8(entry.szExeFile), entry.th32ParentProcessID};
    }
    return processes;
}

// ---- Ports ----

std::string address_text(int family, const void* address) {
    char text[INET6_ADDRSTRLEN] = "";
    inet_ntop(family, address, text, sizeof text);
    return text;
}

// The tables can grow between asking for their size and reading them.
template <typename Read>
Result<std::vector<std::uint64_t>> read_table(const Read& read) {
    DWORD size = 16 * 1024;
    for (int attempt = 0; attempt < 10; ++attempt) {
        std::vector<std::uint64_t> buffer(size / sizeof(std::uint64_t) + 1);
        size = static_cast<DWORD>(buffer.size() * sizeof(std::uint64_t));
        const DWORD error = read(buffer.data(), &size);
        if (error == NO_ERROR) return buffer;
        if (error != ERROR_INSUFFICIENT_BUFFER) return problem_from_error(error);
        size += 4 * 1024;
    }
    return Problem::Unavailable;
}

void add_socket(std::vector<Socket>& sockets, Protocol protocol, std::string address,
                DWORD network_port, DWORD pid) {
    const auto port = ntohs(static_cast<u_short>(network_port));
    if (port == 0) return;
    sockets.push_back({protocol, std::move(address), port, std::vector<Pid>{pid}});
}

template <typename Table>
void add_ipv4(std::vector<Socket>& sockets, Protocol protocol, const void* data) {
    const auto& table = *static_cast<const Table*>(data);
    for (DWORD i = 0; i < table.dwNumEntries; ++i) {
        const auto& row = table.table[i];
        add_socket(sockets, protocol, address_text(AF_INET, &row.dwLocalAddr), row.dwLocalPort,
                   row.dwOwningPid);
    }
}

template <typename Table>
void add_ipv6(std::vector<Socket>& sockets, Protocol protocol, const void* data) {
    const auto& table = *static_cast<const Table*>(data);
    for (DWORD i = 0; i < table.dwNumEntries; ++i) {
        const auto& row = table.table[i];
        add_socket(sockets, protocol, address_text(AF_INET6, row.ucLocalAddr), row.dwLocalPort,
                   row.dwOwningPid);
    }
}

// ---- The platform ----

class WindowsProcess final : public ProcessHandle {
public:
    WindowsProcess(Pid pid, UniqueHandle handle) : pid_(pid), handle_(std::move(handle)) {}

    Result<StartTime> start_time() override {
        if (has_exited(handle_.get())) return Problem::ProcessExited;
        return read_start_time(handle_.get());
    }

    std::optional<Problem> stop(StopMethod method) override {
        if (method != StopMethod::Force) return Problem::Unavailable;

        // The PID cannot be reused while handle_ is open, so this is the same
        // process. Asking for this access only now lets start_time() work for
        // processes that may be read but not stopped.
        const auto process = open_handle(pid_, PROCESS_TERMINATE);
        if (!process.handle) return process.problem;
        if (TerminateProcess(process.handle.get(), 1)) return {};

        // Windows also denies access when the process is already on its way out.
        const DWORD error = GetLastError();
        constexpr DWORD kExitGraceMs = 200;
        if (WaitForSingleObject(handle_.get(), kExitGraceMs) == WAIT_OBJECT_0) {
            return Problem::ProcessExited;
        }
        return problem_from_error(error);
    }

private:
    Pid pid_;
    UniqueHandle handle_;
};

class WindowsPlatform final : public Platform {
public:
    Result<std::vector<Socket>> list_sockets() override {
        std::vector<Socket> sockets;
        for (const ULONG family : {ULONG{AF_INET}, ULONG{AF_INET6}}) {
            const auto tcp = read_table([&](void* data, DWORD* size) {
                return GetExtendedTcpTable(data, size, FALSE, family,
                                           TCP_TABLE_OWNER_PID_LISTENER, 0);
            });
            if (!tcp) return tcp.problem();
            const auto udp = read_table([&](void* data, DWORD* size) {
                return GetExtendedUdpTable(data, size, FALSE, family, UDP_TABLE_OWNER_PID, 0);
            });
            if (!udp) return udp.problem();

            if (family == AF_INET) {
                add_ipv4<MIB_TCPTABLE_OWNER_PID>(sockets, Protocol::Tcp, tcp.value().data());
                add_ipv4<MIB_UDPTABLE_OWNER_PID>(sockets, Protocol::Udp, udp.value().data());
            } else {
                add_ipv6<MIB_TCP6TABLE_OWNER_PID>(sockets, Protocol::Tcp, tcp.value().data());
                add_ipv6<MIB_UDP6TABLE_OWNER_PID>(sockets, Protocol::Udp, udp.value().data());
            }
        }
        // Reading the whole list once is much faster than once for each name.
        auto processes = list_processes();
        const std::lock_guard lock(mutex_);
        processes_ = std::move(processes);
        return sockets;
    }

    Result<std::string> process_name(Pid pid) override {
        const std::lock_guard lock(mutex_);
        auto found = processes_.find(pid);
        if (found == processes_.end()) {
            processes_ = list_processes();
            found = processes_.find(pid);
        }
        if (found == processes_.end()) return Problem::ProcessExited;
        return as_field(found->second.name);
    }

    Result<ProcessInfo> process_info(Pid pid) override {
        // Opened before the list is read, so both describe the same process.
        const auto process = open_handle(pid, kReadAccess);
        if (process.handle && has_exited(process.handle.get())) return Problem::ProcessExited;
        const auto processes = list_processes();
        const auto listed = processes.find(pid);
        if (listed == processes.end()) return Problem::ProcessExited;

        ProcessInfo info{pid,
                         as_field(listed->second.name),
                         Problem::Unavailable,
                         Problem::Unavailable,
                         Problem::Unavailable,
                         Problem::Unavailable,
                         Problem::Unavailable};
        if (process.handle) {
            info.executable = read_executable(process.handle.get());
            info.command_line = read_command_line(process.handle.get());
            info.working_directory = read_working_directory(pid);
            info.start_time = read_start_time(process.handle.get());
        } else if (process.problem == Problem::PermissionDenied) {
            info.executable = Problem::PermissionDenied;
            info.command_line = Problem::PermissionDenied;
            info.working_directory = Problem::PermissionDenied;
            info.start_time = Problem::PermissionDenied;
        }
        info.parent_pid = parent_of(listed->second.parent_pid, info.start_time);
        return info;
    }

    Pid own_pid() override { return GetCurrentProcessId(); }

    bool is_system_process(const ProcessInfo& info) override {
        // 0 is the idle process and 4 is the kernel.
        if (info.pid == 0 || info.pid == 4) return true;

        // Windows itself crashes when one of these is stopped.
        const auto process = open_handle(info.pid, PROCESS_QUERY_LIMITED_INFORMATION);
        BOOL critical = FALSE;
        if (process.handle && IsProcessCritical(process.handle.get(), &critical) && critical) {
            return true;
        }
        if (!info.name) return false;
        constexpr std::string_view names[] = {
            "system",       "registry",     "secure system", "memory compression",
            "smss.exe",     "csrss.exe",    "wininit.exe",   "winlogon.exe",
            "services.exe", "lsass.exe",    "lsaiso.exe",    "svchost.exe",
            "dwm.exe",      "fontdrvhost.exe",
        };
        const auto name = to_lower(info.name.value());
        return std::find(std::begin(names), std::end(names), name) != std::end(names);
    }

    // Windows has no general way to ask another program to exit.
    bool can_stop_politely() override { return false; }

    Result<std::unique_ptr<ProcessHandle>> open_process(Pid pid) override {
        auto process = open_handle(pid, kReadAccess);
        if (!process.handle) return process.problem;
        return std::unique_ptr<ProcessHandle>(
            std::make_unique<WindowsProcess>(pid, std::move(process.handle)));
    }

private:
    // Windows keeps the parent's PID after the parent has exited, when it may
    // already belong to an unrelated process. A parent cannot be younger.
    static Result<Pid> parent_of(Pid parent, const Result<StartTime>& child_start) {
        if (parent == 0) return Problem::Unavailable;
        const auto process = open_handle(parent, kReadAccess);
        if (!process.handle) {
            if (process.problem == Problem::ProcessExited) return Problem::ProcessExited;
            return parent;
        }
        const auto start = read_start_time(process.handle.get());
        if (has_exited(process.handle.get()) ||
            (start && child_start && start.value().id > child_start.value().id)) {
            return Problem::ProcessExited;
        }
        return parent;
    }

    // Protects processes_.
    std::mutex mutex_;
    ProcessList processes_;
};

}  // namespace

std::unique_ptr<Platform> make_platform() { return std::make_unique<WindowsPlatform>(); }

}  // namespace portformance
