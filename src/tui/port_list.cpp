#include "tui/port_list.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>

#include "cli/details.hpp"
#include "core/text.hpp"

namespace portformance::tui {
namespace {

bool same_row(const PortEntry& a, const PortEntry& b) {
    return a.pid == b.pid && a.port == b.port && a.protocol == b.protocol &&
           a.address == b.address;
}

}  // namespace

void PortList::update(std::vector<PortEntry> entries) {
    all_ = std::move(entries);
    refresh(selected_);
}

void PortList::set_search(std::string text) {
    search_ = std::move(text);
    refresh(0);
}

void PortList::move(std::ptrdiff_t rows) {
    if (visible_.empty()) return;
    const auto last = static_cast<std::ptrdiff_t>(visible_.size()) - 1;
    const auto wanted = static_cast<std::ptrdiff_t>(selected_) + rows;
    selected_ = static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(wanted, 0, last));
}

const PortEntry* PortList::selected() const {
    return selected_ < visible_.size() ? &visible_[selected_] : nullptr;
}

void PortList::refresh(std::size_t fallback) {
    std::optional<PortEntry> before;
    if (const auto* entry = selected()) before = *entry;

    visible_.clear();
    std::copy_if(all_.begin(), all_.end(), std::back_inserter(visible_), [&](const auto& entry) {
        const auto columns = cli::port_columns(entry);
        return std::any_of(columns.begin(), columns.end(), [&](const std::string& column) {
            return contains_ignoring_case(column, search_);
        });
    });

    selected_ = visible_.empty() ? 0 : std::min(fallback, visible_.size() - 1);
    if (!before) return;
    const auto select_if = [&](auto matches) {
        const auto found = std::find_if(visible_.begin(), visible_.end(), matches);
        if (found == visible_.end()) return false;
        selected_ = static_cast<std::size_t>(found - visible_.begin());
        return true;
    };
    if (select_if([&](const PortEntry& entry) { return same_row(entry, *before); })) return;
    // The process may have closed that port and still have another one.
    if (before->pid) select_if([&](const PortEntry& entry) { return entry.pid == before->pid; });
}

}  // namespace portformance::tui
