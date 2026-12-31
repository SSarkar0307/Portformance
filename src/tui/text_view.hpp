#pragma once

#include <string>

#include <ftxui/dom/elements.hpp>

namespace portformance::tui {

struct Scroll {
    // The first line on the screen.
    int top = 0;
    // Shows the newest text, like a terminal.
    bool follow_end = false;
    // How many lines fitted when it was drawn last.
    int page = 1;
};

// Text that uses all the space it gets and wraps every line, so that no part of
// a long path or command line is lost. Drawing it keeps `scroll` within the text.
ftxui::Element text_view(const std::string& text, Scroll& scroll);

}  // namespace portformance::tui
