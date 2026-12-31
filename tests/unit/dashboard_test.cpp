#include "tui/dashboard.hpp"

#include <string>
#include <utility>
#include <vector>

#include <ftxui/dom/node.hpp>
#include <ftxui/screen/screen.hpp>
#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace portformance::tui {
namespace {

using ftxui::Event;
using ::testing::Contains;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::StartsWith;

class DashboardTest : public ::testing::Test {
protected:
    int quits = 0;
    std::vector<int> inspected, stopped;
    std::vector<bool> answers;
    ftxui::Dimensions size{80, 14};
    Dashboard dashboard{{
        [this] { ++quits; },
        [this](const PortEntry& chosen) { inspected.push_back(chosen.port); },
        [this](const PortEntry& chosen) { stopped.push_back(chosen.port); },
        [this](bool yes) { answers.push_back(yes); },
    }, [this] { return size; }};

    static PortEntry entry(int port, std::string name) {
        return {Protocol::Tcp, "127.0.0.1", static_cast<std::uint16_t>(port),
                static_cast<Pid>(port + 1), std::move(name)};
    }

    void show_many(int count) {
        std::vector<PortEntry> entries;
        for (int i = 0; i < count; ++i) entries.push_back(entry(1000 + i, "p"));
        dashboard.show(entries);
    }

    // The text on a screen of this size, one string for each line.
    std::vector<std::string> lines(int width = 80, int height = 14) {
        size = {width, height};
        auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(width),
                                            ftxui::Dimension::Fixed(height));
        ftxui::Render(screen, dashboard.Render());
        std::vector<std::string> result;
        for (int y = 0; y < height; ++y) {
            std::string line;
            for (int x = 0; x < width; ++x) {
                // Nothing was drawn in an empty cell.
                line += screen.at(x, y).empty() ? " " : screen.at(x, y);
            }
            result.push_back(line);
        }
        return result;
    }

    std::string screen(int width = 80, int height = 14) {
        std::string all;
        for (const auto& line : lines(width, height)) all += line + "\n";
        return all;
    }

    std::string selected_line() {
        for (const auto& line : lines()) {
            if (line.starts_with("> ")) return line;
        }
        return "";
    }

    void type(const std::string& text) {
        for (const char c : text) dashboard.OnEvent(Event::Character(c));
    }
};

TEST_F(DashboardTest, ShowsThePorts) {
    EXPECT_THAT(screen(), HasSubstr("Reading the ports"));
    dashboard.show(std::vector<PortEntry>{
        entry(4000, "node"),
        {Protocol::Udp, "::", 5353, Problem::PermissionDenied, Problem::PermissionDenied}});
    EXPECT_THAT(screen(), HasSubstr("PORTFORMANCE  2 ports"));
    EXPECT_THAT(screen(), HasSubstr("  PORT  PROTO  PID   PROCESS            ADDRESS"));
    EXPECT_THAT(screen(), HasSubstr("> 4000  TCP    4001  node               127.0.0.1"));
    EXPECT_THAT(screen(), HasSubstr("  5353  UDP    -     permission denied  ::"));
    EXPECT_THAT(screen(), HasSubstr("live, every 2s"));
}

TEST_F(DashboardTest, KeepsTheSelectedPortOnScreen) {
    show_many(50);
    for (int i = 0; i < 30; ++i) dashboard.OnEvent(Event::ArrowDown);
    EXPECT_THAT(selected_line(), HasSubstr("1030"));
    dashboard.OnEvent(Event::End);
    EXPECT_THAT(selected_line(), HasSubstr("1049"));
    dashboard.OnEvent(Event::Home);
    EXPECT_THAT(selected_line(), HasSubstr("1000"));
    dashboard.OnEvent(Event::PageDown);
    const auto page = selected_line();
    EXPECT_THAT(page, Not(HasSubstr("1000")));
    dashboard.OnEvent(Event::PageUp);
    EXPECT_THAT(selected_line(), HasSubstr("1000"));
}

TEST_F(DashboardTest, NarrowWindowShortensTheNameFirst) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "a-very-long-process-name-indeed")});
    EXPECT_THAT(screen(40), HasSubstr("127.0.0.1"));
    EXPECT_THAT(screen(40), HasSubstr("a-very"));
    // The name never disappears.
    EXPECT_THAT(screen(36), HasSubstr("a-very"));
}

TEST_F(DashboardTest, SurvivesATinyWindow) {
    show_many(5);
    for (const int width : {1, 5, 20}) {
        for (const int height : {1, 2, 5}) screen(width, height);
    }
    dashboard.OnEvent(Event::PageDown);
    SUCCEED();
}

TEST_F(DashboardTest, SearchTakesEveryLetterIncludingQ) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node"), entry(5000, "rabbitmq")});
    type("/MQ");
    EXPECT_EQ(quits, 0);
    EXPECT_THAT(screen(), HasSubstr("Search: MQ"));
    EXPECT_THAT(screen(), HasSubstr("1 of 2 ports"));
    EXPECT_THAT(screen(), Not(HasSubstr("node")));

    dashboard.OnEvent(Event::Return);
    EXPECT_THAT(screen(), Not(HasSubstr("node")));
    type("q");
    EXPECT_EQ(quits, 1);

    dashboard.OnEvent(Event::Escape);
    EXPECT_THAT(screen(), HasSubstr("node"));
    EXPECT_THAT(screen(), Not(HasSubstr("Search:")));
}

TEST_F(DashboardTest, CtrlCQuitsEvenWhileSearching) {
    type("/");
    dashboard.OnEvent(Event::CtrlC);
    EXPECT_EQ(quits, 1);
}

TEST_F(DashboardTest, BackspaceRemovesAWholeCharacter) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "caf\xC3\xA9")});
    type("/f");
    dashboard.OnEvent(Event::Character("\xC3\xA9"));
    EXPECT_THAT(screen(), HasSubstr("Search: f\xC3\xA9"));
    dashboard.OnEvent(Event::Backspace);
    EXPECT_THAT(screen(), HasSubstr("Search: f "));
    dashboard.OnEvent(Event::Backspace);
    dashboard.OnEvent(Event::Backspace);
    EXPECT_THAT(screen(), HasSubstr("1 port"));
}

TEST_F(DashboardTest, SaysWhenNothingMatches) {
    dashboard.show(std::vector<PortEntry>{});
    EXPECT_THAT(screen(), HasSubstr("No ports are in use."));
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    type("/zzz");
    EXPECT_THAT(screen(), HasSubstr("No matching ports."));
}

TEST_F(DashboardTest, KeepsTheLastListWhenARefreshFails) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    dashboard.show(Problem::Unavailable);
    EXPECT_THAT(screen(), HasSubstr("node"));
    EXPECT_THAT(screen(), HasSubstr("Could not refresh the ports: unavailable"));
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    EXPECT_THAT(screen(), Not(HasSubstr("Could not refresh")));
}

TEST_F(DashboardTest, NamesCannotControlTheTerminal) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "a\x1b[2Jb")});
    EXPECT_THAT(screen(), HasSubstr("a?[2Jb"));
}

TEST_F(DashboardTest, EnterInspectsTheSelectedProcess) {
    dashboard.OnEvent(Event::Return);
    EXPECT_THAT(inspected, IsEmpty());

    dashboard.show(std::vector<PortEntry>{entry(4000, "node"), entry(5000, "nginx")});
    dashboard.OnEvent(Event::ArrowDown);
    dashboard.OnEvent(Event::Return);
    EXPECT_THAT(inspected, ElementsAre(5000));
    EXPECT_THAT(screen(), HasSubstr("Inspect TCP 127.0.0.1:5000"));
    EXPECT_THAT(screen(), HasSubstr("Please wait"));

    dashboard.add_text("Name  nginx\n");
    dashboard.finish();
    EXPECT_THAT(screen(), HasSubstr("Name  nginx"));
    EXPECT_THAT(screen(), Not(HasSubstr("node")));
    dashboard.OnEvent(Event::Escape);
    EXPECT_THAT(selected_line(), HasSubstr("5000"));
}

TEST_F(DashboardTest, StopsTheInspectedProcessEvenIfTheListChanges) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node"), entry(5000, "nginx")});
    dashboard.OnEvent(Event::Return);
    dashboard.finish();
    dashboard.show(std::vector<PortEntry>{entry(5000, "nginx")});
    type("k");
    EXPECT_THAT(stopped, ElementsAre(4000));
}

TEST_F(DashboardTest, OnlyYAnswersYes) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    type("K");
    EXPECT_THAT(stopped, ElementsAre(4000));
    // Nothing was asked yet, so these must not count.
    type("yk");
    dashboard.OnEvent(Event::Return);
    dashboard.OnEvent(Event::Escape);
    EXPECT_THAT(answers, IsEmpty());

    for (const auto& no : {Event::Character('n'), Event::Escape, Event::Return}) {
        dashboard.ask("Stop it?");
        EXPECT_THAT(screen(), HasSubstr("Stop it? [y/N]"));
        type("xq ");
        dashboard.OnEvent(no);
        EXPECT_THAT(screen(), Not(HasSubstr("Stop it?")));
    }
    EXPECT_THAT(answers, ElementsAre(false, false, false));
    EXPECT_EQ(quits, 0);

    dashboard.ask("Stop it?");
    type("yy");
    EXPECT_THAT(answers, ElementsAre(false, false, false, true));
    EXPECT_THAT(stopped, ElementsAre(4000));
}

TEST_F(DashboardTest, CtrlCQuitsWhileAsking) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    type("k");
    dashboard.ask("Stop it?");
    dashboard.OnEvent(Event::CtrlC);
    EXPECT_EQ(quits, 1);
    EXPECT_THAT(answers, IsEmpty());
}

TEST_F(DashboardTest, LongDetailsWrapAndScrollButTheWarningAndQuestionStayVisible) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    type("k");
    dashboard.add_text("FIRST\n" + std::string(2000, 'x') + "LAST\nWarning: Docker\n");
    dashboard.ask("Stop it?");
    EXPECT_THAT(screen(), HasSubstr("LAST"));
    EXPECT_THAT(screen(), HasSubstr("Warning: Docker"));
    EXPECT_THAT(screen(), HasSubstr("Stop it? [y/N]"));
    for (int i = 0; i < 20; ++i) {
        dashboard.OnEvent(Event::PageUp);
        screen();
    }
    EXPECT_THAT(screen(), HasSubstr("FIRST"));
    EXPECT_THAT(screen(), HasSubstr("Stop it? [y/N]"));
    for (const int width : {1, 2, 3, 20}) {
        for (const int height : {1, 4, 7}) screen(width, height);
    }
}

TEST_F(DashboardTest, WrapsAtSpacesAndKeepsWideCharactersWhole) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    dashboard.OnEvent(Event::Return);
    std::string text = "one two three " + std::string(22, 'x') + " four\n";
    for (int i = 0; i < 21; ++i) text += "\xE4\xB8\xAD";
    dashboard.add_text(text + "\n");
    const auto rows = lines(37, 20);
    EXPECT_THAT(rows, Contains(StartsWith("one two three " + std::string(22, 'x') + " ")));
    EXPECT_THAT(rows, Contains(StartsWith("four ")));
    // 37 columns hold 18 of these, and the rest go to the next line.
    std::string wide;
    for (int i = 0; i < 18; ++i) wide += "\xE4\xB8\xAD ";
    EXPECT_THAT(rows, Contains(wide + " "));
    EXPECT_THAT(rows, Contains(StartsWith("\xE4\xB8\xAD \xE4\xB8\xAD \xE4\xB8\xAD   ")));
}

TEST_F(DashboardTest, EveryKeyIsShownInANarrowWindow) {
    show_many(50);
    type("/p");
    dashboard.OnEvent(Event::Return);
    for (const int height : {8, 13, 24}) {
        const auto all = screen(36, height);
        for (const char* key : {"Enter Inspect", "K Stop", "/ Search", "Esc Clear", "Q Quit"}) {
            EXPECT_THAT(all, HasSubstr(key)) << height;
        }
        EXPECT_THAT(all, HasSubstr("> 1000")) << height;
        EXPECT_THAT(all, HasSubstr("50 of 50 ports")) << height;
    }
}

TEST_F(DashboardTest, TheQuestionAndTheLastWarningFitInTheSmallestWindow) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    type("k");
    dashboard.add_text("Name  node\nThis cannot save its work.\n");
    dashboard.ask("Force PID 12345 (some-program.exe) to stop?");
    const auto all = screen(36, 8);
    EXPECT_THAT(all, HasSubstr("This cannot save its work."));
    EXPECT_THAT(all, HasSubstr("Force PID 12345"));
    EXPECT_THAT(all, HasSubstr("[y/N]"));
    EXPECT_THAT(all, HasSubstr("Y Yes"));
}

TEST_F(DashboardTest, NothingCanBeConfirmedWhileTheWindowIsTooSmall) {
    dashboard.show(std::vector<PortEntry>{entry(4000, "node")});
    type("k");
    dashboard.ask("Stop it?");
    for (const auto& [width, height] : {std::pair{35, 24}, std::pair{80, 7}}) {
        EXPECT_THAT(screen(width, height), HasSubstr("Make the window larger."));
        type("y");
        EXPECT_THAT(answers, IsEmpty());
    }
    EXPECT_THAT(screen(), HasSubstr("Stop it? [y/N]"));
    type("y");
    EXPECT_THAT(answers, ElementsAre(true));
}

TEST_F(DashboardTest, SelectionStaysOnScreenAfterResizing) {
    show_many(50);
    for (int i = 0; i < 40; ++i) dashboard.OnEvent(Event::ArrowDown);
    for (const auto& [width, height] :
         {std::pair{80, 40}, std::pair{36, 8}, std::pair{10, 3}, std::pair{200, 60}}) {
        const bool readable = width >= 36;
        EXPECT_THAT(screen(width, height), HasSubstr(readable ? "> 1040" : "Make"))
            << width << "x" << height;
    }
}

}  // namespace
}  // namespace portformance::tui
