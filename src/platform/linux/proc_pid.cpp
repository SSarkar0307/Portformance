#include "platform/linux/proc_pid.hpp"

#include <algorithm>
#include <iterator>
#include <sstream>
#include <vector>

namespace portformance::linux_proc {

std::optional<Stat> parse_stat(std::string_view content) {
    // The second field is the name in brackets. It can contain spaces and
    // brackets, so start after the last one.
    const auto name_end = content.rfind(')');
    if (name_end == std::string_view::npos) return std::nullopt;

    std::istringstream fields{std::string(content.substr(name_end + 1))};
    std::string state, skipped;
    long threads = 0;
    Stat stat{};
    fields >> state >> stat.parent_pid;  // Fields 3 and 4.
    for (int i = 5; i < 20; ++i) fields >> skipped;
    fields >> threads >> skipped >> stat.start_ticks;  // Fields 20 to 22.
    if (!fields) return std::nullopt;
    // The first thread can end before the others. The process still runs then.
    stat.exited = (state == "Z" || state == "X") && threads <= 1;
    return stat;
}

std::string join_command_line(std::string_view content) {
    while (content.ends_with('\0')) content.remove_suffix(1);
    // Some programs replace their arguments with one descriptive line, such as
    // "nginx: master process", which should be shown as it is.
    if (content.find('\0') == std::string_view::npos) return std::string(content);

    std::string line;
    while (true) {
        const auto end = content.find('\0');
        const auto argument = content.substr(0, end);
        if (!line.empty()) line += ' ';
        if (argument.empty() || argument.find_first_of(" \t\n\"'\\") != std::string_view::npos) {
            line += '\'';
            for (const char c : argument) {
                if (c == '\'') {
                    line += "'\\''";
                } else {
                    line += c;
                }
            }
            line += '\'';
        } else {
            line += argument;
        }
        if (end == std::string_view::npos) return line;
        content.remove_prefix(end + 1);
    }
}

bool is_core_process(const ProcessInfo& info) {
    if (info.pid == 1) return true;

    // Kernel threads are children of PID 2 and have no command line. In a
    // container, PID 2 can be an ordinary process, which does have one.
    const bool under_kernel = info.pid == 2 || info.parent_pid == Result<Pid>(Pid{2});
    if (under_kernel && !info.command_line) return true;

    if (!info.name) return false;
    constexpr std::string_view names[] = {
        "init",           "systemd",          "systemd-journald", "systemd-logind",
        "systemd-udevd",  "systemd-networkd", "systemd-resolved", "dbus-daemon",
        "dbus-broker",    "dbus-broker-launch",
    };
    // The kernel may have cut the name to 15 characters.
    const auto shortened = [](std::string_view name) { return name.substr(0, 15); };
    return std::any_of(std::begin(names), std::end(names), [&](std::string_view name) {
        return shortened(info.name.value()) == shortened(name);
    });
}

}  // namespace portformance::linux_proc
