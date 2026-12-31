#include "tui/dashboard.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <tuple>
#include <utility>

#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/string.hpp>

#include "cli/details.hpp"
#include "cli/text.hpp"

namespace portformance::tui {
namespace {

using namespace ftxui;

using Widths = std::array<int, std::tuple_size_v<cli::PortColumns>>;
constexpr std::size_t kProcessColumn = 3;

Element render_row(const cli::PortColumns& columns, const Widths& widths, bool selected) {
    Elements cells{text(selected ? "> " : "  ")};
    for (std::size_t i = 0; i < columns.size(); ++i) {
        auto cell = text(columns[i]) | size(WIDTH, EQUAL, widths[i]);
        // In a narrow window, long names give way first.
        cells.push_back(i == kProcessColumn ? std::move(cell) | xflex_shrink : std::move(cell));
        if (i + 1 < columns.size()) cells.push_back(text("  "));
    }
    return hbox(std::move(cells));
}

// Removes the last character, which can be several bytes long.
void remove_last_character(std::string& text) {
    while (!text.empty()) {
        const auto byte = static_cast<unsigned char>(text.back());
        text.pop_back();
        if ((byte & 0xC0) != 0x80) return;
    }
}

}  // namespace

Dashboard::Dashboard(std::function<void()> quit) : quit_(std::move(quit)) {}

void Dashboard::show(Result<std::vector<PortEntry>> ports) {
    if (ports) {
        ports_.update(ports.value());
        loaded_ = true;
        problem_.reset();
    } else {
        problem_ = ports.problem();
    }
}

Element Dashboard::render_ports() {
    if (ports_.visible().empty()) {
        std::string message = "No ports are in use.";
        if (!loaded_) message = problem_ ? "" : "Reading the ports...";
        else if (ports_.total() != 0) message = "No matching ports.";
        return vbox({text("  " + message) | dim, filler()});
    }

    std::vector<cli::PortColumns> rows{cli::kPortTitles};
    for (const auto& entry : ports_.visible()) rows.push_back(cli::port_columns(entry));
    Widths widths{};
    for (const auto& row : rows) {
        for (std::size_t i = 0; i < row.size(); ++i) {
            widths[i] = std::max(widths[i], string_width(row[i]));
        }
    }

    Elements lines;
    for (std::size_t i = 1; i < rows.size(); ++i) {
        const bool selected = i - 1 == ports_.selected_index();
        auto line = render_row(rows[i], widths, selected);
        lines.push_back(selected ? std::move(line) | inverted | focus : std::move(line));
    }
    return vbox({
        // The space is above the scroll bar.
        hbox({render_row(rows[0], widths, false) | bold | xflex, text(" ")}),
        vbox(std::move(lines)) | vscroll_indicator | yframe | yflex | reflect(rows_box_),
    });
}

Element Dashboard::OnRender() {
    std::string count;
    if (loaded_) {
        count = std::to_string(ports_.total()) + (ports_.total() == 1 ? " port" : " ports");
        if (!ports_.search().empty()) {
            count = std::to_string(ports_.visible().size()) + " of " + count;
        }
    }

    Elements screen{
        hbox({text("PORTFORMANCE") | bold, text("  " + count) | dim, filler(),
              text("live, every 2s") | dim}),
        text(""),
        render_ports() | yflex,
        text(""),
    };
    if (problem_) {
        screen.push_back(text("Could not refresh the ports: " + std::string(to_string(*problem_))) |
                         color(Color::Red));
    }
    if (searching_ || !ports_.search().empty()) {
        screen.push_back(hbox({text("Search: "), text(cli::printable(ports_.search())) | bold,
                               text(searching_ ? " " : "") | inverted}));
    }
    std::string keys = "↑↓ Move   / Search   Q Quit";
    if (searching_) keys = "↑↓ Move   Enter Done   Esc Clear";
    else if (!ports_.search().empty()) keys = "↑↓ Move   / Search   Esc Clear search   Q Quit";
    screen.push_back(text(keys) | dim);
    return vbox(std::move(screen));
}

bool Dashboard::on_move(const Event& event) {
    const std::ptrdiff_t page = std::max(1, rows_box_.y_max - rows_box_.y_min);
    const auto end = static_cast<std::ptrdiff_t>(ports_.visible().size());
    if (event == Event::ArrowUp) ports_.move(-1);
    else if (event == Event::ArrowDown) ports_.move(1);
    else if (event == Event::PageUp) ports_.move(-page);
    else if (event == Event::PageDown) ports_.move(page);
    else if (event == Event::Home) ports_.move(-end);
    else if (event == Event::End) ports_.move(end);
    else return false;
    return true;
}

bool Dashboard::on_search(const Event& event) {
    if (event == Event::Return) {
        searching_ = false;
    } else if (event == Event::Backspace) {
        auto text = ports_.search();
        remove_last_character(text);
        ports_.set_search(std::move(text));
    } else if (event.is_character()) {
        ports_.set_search(ports_.search() + event.character());
    } else {
        return false;
    }
    return true;
}

bool Dashboard::OnEvent(Event event) {
    if (event == Event::CtrlC) {
        quit_();
        return true;
    }
    if (on_move(event)) return true;
    if (event == Event::Escape) {
        searching_ = false;
        ports_.set_search("");
        return true;
    }
    if (searching_) return on_search(event);

    if (event == Event::Character('/')) searching_ = true;
    else if (event == Event::Character('q') || event == Event::Character('Q')) quit_();
    else return false;
    return true;
}

}  // namespace portformance::tui
