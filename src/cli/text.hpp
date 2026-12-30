#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace portformance::cli {

// Replaces control characters with '?'. Process names and paths are chosen by
// other programs, so they could otherwise send commands to the terminal.
std::string printable(std::string_view text);

// The number of characters in UTF-8 text.
std::size_t text_width(std::string_view text);

}  // namespace portformance::cli
