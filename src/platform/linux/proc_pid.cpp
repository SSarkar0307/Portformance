#include "platform/linux/proc_pid.hpp"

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
    Stat stat{};
    fields >> state >> stat.parent_pid;                // Fields 3 and 4.
    for (int i = 5; i < 22; ++i) fields >> skipped;
    fields >> stat.start_ticks;                        // Field 22.
    if (!fields) return std::nullopt;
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

}  // namespace portformance::linux_proc
