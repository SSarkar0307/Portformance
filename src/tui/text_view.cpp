#include "tui/text_view.hpp"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include <ftxui/dom/node.hpp>
#include <ftxui/screen/string.hpp>

namespace portformance::tui {
namespace {

// One string for each column. An empty one follows a character that is two
// columns wide.
using Line = std::vector<std::string>;

std::vector<Line> split_lines(const std::string& text) {
    std::vector<Line> lines;
    for (std::size_t start = 0; start < text.size();) {
        const auto end = std::min(text.find('\n', start), text.size());
        lines.push_back(ftxui::Utf8ToGlyphs(text.substr(start, end - start)));
        start = end + 1;
    }
    return lines;
}

// Breaks at the last space that fits, or inside a word that is too long.
std::vector<Line> wrap(const std::vector<Line>& lines, std::size_t width) {
    std::vector<Line> result;
    for (const auto& line : lines) {
        std::size_t start = 0;
        while (line.size() - start > width) {
            auto end = start + width;
            while (end > start && line[end] != " ") --end;
            auto next = end + 1;
            if (end == start) {
                end = start + width;
                if (line[end].empty() && width > 1) --end;
                next = end;
            }
            result.emplace_back(line.begin() + static_cast<std::ptrdiff_t>(start),
                                line.begin() + static_cast<std::ptrdiff_t>(end));
            start = next;
        }
        result.emplace_back(line.begin() + static_cast<std::ptrdiff_t>(start), line.end());
    }
    return result;
}

class TextView final : public ftxui::Node {
public:
    TextView(const std::string& text, Scroll& scroll)
        : lines_(split_lines(text)), scroll_(scroll) {}

    void ComputeRequirement() override {
        requirement_ = {};
        requirement_.flex_grow_x = requirement_.flex_grow_y = 1;
        requirement_.flex_shrink_x = requirement_.flex_shrink_y = 1;
    }

    void Render(ftxui::Screen& screen) override {
        const int width = box_.x_max - box_.x_min + 1;
        const int height = box_.y_max - box_.y_min + 1;
        if (width < 1 || height < 1) return;

        auto lines = wrap(lines_, static_cast<std::size_t>(width));
        const bool overflows = static_cast<int>(lines.size()) > height;
        // Leaves room for the scroll bar.
        if (overflows && width > 2) lines = wrap(lines_, static_cast<std::size_t>(width - 2));

        const int count = static_cast<int>(lines.size());
        const int last_top = std::max(0, count - height);
        scroll_.page = height;
        scroll_.top = scroll_.follow_end ? last_top : std::clamp(scroll_.top, 0, last_top);
        for (int y = 0; y < height && scroll_.top + y < count; ++y) {
            const auto& line = lines[static_cast<std::size_t>(scroll_.top + y)];
            for (std::size_t x = 0; x < line.size(); ++x) {
                const int column = box_.x_min + static_cast<int>(x);
                screen.PixelAt(column, box_.y_min + y).character = line[x];
            }
        }
        if (!overflows || width <= 2) return;
        const int bar = std::max(1, height * height / count);
        const int bar_top = last_top == 0 ? 0 : (height - bar) * scroll_.top / last_top;
        for (int y = bar_top; y < bar_top + bar; ++y) {
            screen.PixelAt(box_.x_max, box_.y_min + y).character = "┃";
        }
    }

private:
    std::vector<Line> lines_;
    Scroll& scroll_;
};

}  // namespace

ftxui::Element text_view(const std::string& text, Scroll& scroll) {
    return std::make_shared<TextView>(text, scroll);
}

}  // namespace portformance::tui
