#include "platform/command_line.hpp"

namespace portformance {

std::string join_command_line(std::string_view arguments) {
    while (arguments.ends_with('\0')) arguments.remove_suffix(1);
    // Some programs replace their arguments with one descriptive line, such as
    // "nginx: master process", which should be shown as it is.
    if (arguments.find('\0') == std::string_view::npos) return std::string(arguments);

    std::string line;
    while (true) {
        const auto end = arguments.find('\0');
        const auto argument = arguments.substr(0, end);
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
        arguments.remove_prefix(end + 1);
    }
}

}  // namespace portformance
