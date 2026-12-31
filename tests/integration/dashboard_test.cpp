// Runs the real dashboard in a real terminal, and checks that the terminal is
// normal again afterwards. For Linux and macOS.

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

namespace portformance::testing {
namespace {

using ::testing::HasSubstr;
using ::testing::Not;

constexpr std::chrono::seconds kPatience{10};

const std::string kLeaveDashboard = "\x1b[?1049l";
const std::string kShowCursor = "\x1b[?25h";
const std::string kWrapLines = "\x1b[?7h";

// A terminal with one program in it.
class TerminalProgram {
public:
    explicit TerminalProgram(const char* path) {
        master_ = posix_openpt(O_RDWR | O_NOCTTY);
        if (master_ < 0 || grantpt(master_) != 0 || unlockpt(master_) != 0) {
            throw std::runtime_error("no terminal");
        }
        const std::string name = ptsname(master_);
        // Kept open, so that the settings can be read after the program ends.
        terminal_ = open(name.c_str(), O_RDWR | O_NOCTTY);
        resize(80, 24);
        tcgetattr(terminal_, &before_);

        pid_ = fork();
        if (pid_ == 0) {
            setsid();
            const int input = open(name.c_str(), O_RDWR);
            ioctl(input, TIOCSCTTY, 0);
            for (const int target : {0, 1, 2}) dup2(input, target);
            for (const int extra : {input, master_, terminal_}) {
                if (extra > 2) close(extra);
            }
            // Programs in the background start with some of these ignored.
            for (const int asked : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) signal(asked, SIG_DFL);
            setenv("TERM", "xterm-256color", 1);
            execl(path, path, static_cast<char*>(nullptr));
            _exit(127);
        }
    }
    ~TerminalProgram() {
        if (!ended_) {
            kill(pid_, SIGKILL);
            waitpid(pid_, nullptr, 0);
        }
        hang_up();
    }
    TerminalProgram(const TerminalProgram&) = delete;
    TerminalProgram& operator=(const TerminalProgram&) = delete;

    pid_t pid() const { return pid_; }
    const std::string& output() const { return output_; }

    void resize(unsigned short columns, unsigned short rows) {
        const winsize size{rows, columns, 0, 0};
        ioctl(terminal_, TIOCSWINSZ, &size);
        if (pid_ > 0) kill(pid_, SIGWINCH);
    }

    void press(const std::string& keys) {
        if (write(master_, keys.data(), keys.size()) < 0) throw std::runtime_error("write");
    }

    // Waits until the program writes this, after what was read before.
    bool shows(const std::string& text) {
        const auto start = output_.size();
        return wait([&] { return output_.find(text, start) != std::string::npos; });
    }

    // The status from waitpid(), or -1 when the program does not end.
    int wait_for_end() {
        int status = -1;
        ended_ = wait([&] { return waitpid(pid_, &status, WNOHANG) == pid_; });
        read_output(0);
        return ended_ ? status : -1;
    }

    bool settings_are_restored() const {
        termios now{};
        tcgetattr(terminal_, &now);
        return now.c_iflag == before_.c_iflag && now.c_oflag == before_.c_oflag &&
               now.c_cflag == before_.c_cflag && now.c_lflag == before_.c_lflag;
    }

    // As when the user closes the window.
    void hang_up() {
        if (terminal_ >= 0) close(terminal_);
        if (master_ >= 0) close(master_);
        terminal_ = master_ = -1;
    }

private:
    template <typename Condition>
    bool wait(const Condition& condition) {
        const auto end = std::chrono::steady_clock::now() + kPatience;
        while (!condition()) {
            if (std::chrono::steady_clock::now() > end) return false;
            read_output(20);
        }
        return true;
    }

    void read_output(int milliseconds) {
        pollfd ready{master_, POLLIN, 0};
        if (master_ < 0) {
            usleep(static_cast<useconds_t>(milliseconds) * 1000);
            return;
        }
        while (poll(&ready, 1, milliseconds) > 0 && (ready.revents & POLLIN) != 0) {
            char buffer[4096];
            const auto count = read(master_, buffer, sizeof buffer);
            if (count <= 0) return;
            output_.append(buffer, static_cast<std::size_t>(count));
            milliseconds = 0;
        }
    }

    int master_ = -1;
    int terminal_ = -1;
    pid_t pid_ = -1;
    bool ended_ = false;
    termios before_{};
    std::string output_;
};

void expect_restored(const TerminalProgram& program) {
    EXPECT_TRUE(program.settings_are_restored());
    for (const auto& code : {kLeaveDashboard, kShowCursor, kWrapLines}) {
        EXPECT_THAT(program.output(), HasSubstr(code));
    }
}

TEST(DashboardIntegration, QuitsAndRestoresTheTerminal) {
    for (const char* key : {"q", "\x03"}) {
        TerminalProgram program(PORTFORMANCE_PATH);
        ASSERT_TRUE(program.shows("Quit"));
        EXPECT_FALSE(program.settings_are_restored());
        EXPECT_THAT(program.output(), Not(HasSubstr(kLeaveDashboard)));
        program.press(key);
        const int status = program.wait_for_end();
        ASSERT_TRUE(WIFEXITED(status));
        EXPECT_EQ(WEXITSTATUS(status), 0);
        expect_restored(program);
    }
}

TEST(DashboardIntegration, RestoresTheTerminalWhenAnotherProgramEndsIt) {
    for (const int signal : {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGABRT}) {
        SCOPED_TRACE(signal);
        TerminalProgram program(PORTFORMANCE_PATH);
        ASSERT_TRUE(program.shows("Quit"));
        kill(program.pid(), signal);
        const int status = program.wait_for_end();
        // Whoever sent the signal can still see that it worked.
        ASSERT_TRUE(WIFSIGNALED(status));
        EXPECT_EQ(WTERMSIG(status), signal);
        expect_restored(program);
    }
}

TEST(DashboardIntegration, RestoresTheTerminalAfterAnError) {
    TerminalProgram program(BROKEN_DASHBOARD_PATH);
    ASSERT_TRUE(program.shows("No ports are in use."));
    const int status = program.wait_for_end();
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 1);
    expect_restored(program);
    // On the normal screen, where the user can still read it.
    const auto message = program.output().find("error: broken on purpose");
    ASSERT_NE(message, std::string::npos);
    EXPECT_GT(message, program.output().find(kLeaveDashboard));
}

TEST(DashboardIntegration, EndsWhenTheWindowIsClosed) {
    TerminalProgram program(PORTFORMANCE_PATH);
    ASSERT_TRUE(program.shows("Quit"));
    program.hang_up();
    EXPECT_NE(program.wait_for_end(), -1);
}

TEST(DashboardIntegration, FollowsTheWindowSize) {
    TerminalProgram program(PORTFORMANCE_PATH);
    ASSERT_TRUE(program.shows("Inspect"));
    program.resize(20, 5);
    ASSERT_TRUE(program.shows("larger"));
    program.resize(120, 40);
    ASSERT_TRUE(program.shows("Inspect"));
    program.press("q");
    EXPECT_EQ(program.wait_for_end(), 0);
}

}  // namespace
}  // namespace portformance::testing
