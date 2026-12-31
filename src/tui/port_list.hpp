#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/types.hpp"

namespace portformance::tui {

// The ports on the dashboard: which ones the search lets through, and which one
// is selected.
class PortList {
public:
    // Replaces the ports and keeps the same process selected. If it is gone, the
    // selection stays at the same place in the list.
    void update(std::vector<PortEntry> entries);

    // Shows only the ports with this text in any column, ignoring ASCII case.
    void set_search(std::string text);
    const std::string& search() const { return search_; }

    // Moves the selection and stops at the ends.
    void move(std::ptrdiff_t rows);

    const std::vector<PortEntry>& visible() const { return visible_; }
    std::size_t total() const { return all_.size(); }
    // Null when no port is visible.
    const PortEntry* selected() const;
    std::size_t selected_index() const { return selected_; }

private:
    void refresh(std::size_t fallback);

    std::vector<PortEntry> all_;
    std::vector<PortEntry> visible_;
    std::string search_;
    std::size_t selected_ = 0;
};

}  // namespace portformance::tui
