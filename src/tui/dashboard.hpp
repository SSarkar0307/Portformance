#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <ftxui/component/component_base.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/screen/box.hpp>
#include <ftxui/screen/terminal.hpp>

#include "core/types.hpp"
#include "tui/port_list.hpp"
#include "tui/text_view.hpp"

namespace portformance::tui {

// What the keys ask for. Inspecting and stopping answer later, through
// add_text(), ask() and finish().
struct DashboardActions {
    std::function<void()> quit;
    std::function<void(const PortEntry&)> inspect;
    std::function<void(const PortEntry&)> stop;
    // The user's answer after ask().
    std::function<void(bool)> answer;
};

// The dashboard's one screen: the ports, or a panel about one process. It only
// draws and reacts to keys. Somebody else does the work.
class Dashboard final : public ftxui::ComponentBase {
public:
    // `size` gives the size of the window that the next drawing is for.
    explicit Dashboard(DashboardActions actions,
                       std::function<ftxui::Dimensions()> size = ftxui::Terminal::Size);

    // Shows a new list. After a problem, the last list stays with a warning.
    void show(Result<std::vector<PortEntry>> ports);

    // These change the panel that opened for the last inspect or stop.
    void add_text(const std::string& text);
    void ask(std::string question);
    void finish();

    ftxui::Element OnRender() override;
    bool OnEvent(ftxui::Event event) override;
    bool Focusable() const override { return true; }

private:
    struct Panel {
        PortEntry entry;
        bool stopping;
        std::string text;
        // Empty when there is nothing to answer.
        std::string question;
        bool finished = false;
        Scroll scroll;
    };

    void open_panel(PortEntry entry, bool stopping);
    bool on_panel(const ftxui::Event& event);
    bool on_move(const ftxui::Event& event);
    bool on_search(const ftxui::Event& event);
    bool window_too_small() const;
    // In a low window, the empty lines make room for the ports.
    bool window_is_low() const;
    ftxui::Element render_ports();
    ftxui::Element render_list();
    ftxui::Element render_panel();

    DashboardActions actions_;
    std::function<ftxui::Dimensions()> size_;
    PortList ports_;
    bool loaded_ = false;
    std::optional<Problem> problem_;
    // True while keys go to the search text.
    bool searching_ = false;
    // Where the rows were drawn last, to know how many fit on a page.
    ftxui::Box rows_box_;
    // Covers the list while it is open.
    std::optional<Panel> panel_;
};

}  // namespace portformance::tui
