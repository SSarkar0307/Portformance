#pragma once

#include <functional>
#include <optional>
#include <vector>

#include <ftxui/component/component_base.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/screen/box.hpp>

#include "core/types.hpp"
#include "tui/port_list.hpp"

namespace portformance::tui {

// The dashboard's one screen. It only draws and reacts to keys. Somebody else
// reads the ports and hands them over.
class Dashboard final : public ftxui::ComponentBase {
public:
    explicit Dashboard(std::function<void()> quit);

    // Shows a new list. After a problem, the last list stays with a warning.
    void show(Result<std::vector<PortEntry>> ports);

    ftxui::Element OnRender() override;
    bool OnEvent(ftxui::Event event) override;
    bool Focusable() const override { return true; }

private:
    bool on_move(const ftxui::Event& event);
    bool on_search(const ftxui::Event& event);
    ftxui::Element render_ports();

    std::function<void()> quit_;
    PortList ports_;
    bool loaded_ = false;
    std::optional<Problem> problem_;
    // True while keys go to the search text.
    bool searching_ = false;
    // Where the rows were drawn last, to know how many fit on a page.
    ftxui::Box rows_box_;
};

}  // namespace portformance::tui
