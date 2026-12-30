#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "action_input.hpp"
#include "cli/app.hpp"
#include "cli/exit_code.hpp"
#include "core/stop.hpp"
#include "helper_process.hpp"

namespace portformance {
namespace {

using testing::ActionInput;
using testing::HelperProcess;
using ::testing::HasSubstr;

using std::chrono::milliseconds;

// What a script needs to stop a process: Windows can only force it.
#ifdef _WIN32
const std::vector<std::string> kScriptFlags = {"--yes", "--force"};
#else
const std::vector<std::string> kScriptFlags = {"--yes"};
#endif

class KillIntegration : public ::testing::Test {
protected:
    std::unique_ptr<Platform> platform = make_platform();
    std::ostringstream out, err;
    Sleep sleep = real_sleep;

    int script(std::vector<std::string> args) {
        args.insert(args.begin(), "kill");
        return cli::run(std::move(args), platform.get(), out, err, {nullptr, sleep});
    }

    int script_stop(std::vector<std::string> args) {
        args.insert(args.end(), kScriptFlags.begin(), kScriptFlags.end());
        return script(std::move(args));
    }

    int answer(std::string answers, std::vector<std::string> args,
               std::function<void()> while_asking = [] {}) {
        ActionInput buffer(std::move(while_asking), std::move(answers));
        std::istream input(&buffer);
        args.insert(args.begin(), "kill");
        return cli::run(std::move(args), platform.get(), out, err, {&input, sleep});
    }

    static std::string port_of(const HelperProcess& helper) {
        return std::to_string(helper.port());
    }
};

TEST_F(KillIntegration, StopsOnlyTheProcessOnThatPort) {
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    HelperProcess other({"tcp", "127.0.0.1", "0"});

    EXPECT_EQ(answer("y\n", {port_of(target)}), cli::kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("Port " + port_of(target) + " is free."));
    EXPECT_FALSE(target.is_running());
    EXPECT_TRUE(other.is_running());
}

TEST_F(KillIntegration, StopsAUdpProcess) {
    HelperProcess target({"udp", "127.0.0.1", "0"});
    EXPECT_EQ(script_stop({port_of(target)}), cli::kSuccess);
    EXPECT_FALSE(target.is_running());
}

TEST_F(KillIntegration, CancellingLeavesTheProcessRunning) {
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    EXPECT_EQ(answer("n\n", {port_of(target)}), cli::kFailure);
    EXPECT_EQ(answer("n\n", {port_of(target), "--force"}), cli::kFailure);
    EXPECT_EQ(script({port_of(target)}), cli::kWrongUsage);
    EXPECT_TRUE(target.is_running());
}

#ifdef _WIN32

TEST_F(KillIntegration, SaysThatTheStopIsForcedBeforeAsking) {
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    EXPECT_EQ(script({port_of(target), "--yes"}), cli::kWrongUsage);
    EXPECT_THAT(err.str(), HasSubstr("--force"));
    EXPECT_EQ(answer("n\n", {port_of(target)}), cli::kFailure);
    const auto notice = out.str().find("the stop is forced");
    ASSERT_NE(notice, std::string::npos);
    EXPECT_LT(notice, out.str().find("[y/N]"));
    EXPECT_TRUE(target.is_running());
}

TEST_F(KillIntegration, CannotStopAProcessItMayNotRead) {
    HelperProcess target({"tcp", "127.0.0.1", "0", "--private"});
    if (platform->open_process(target.pid())) GTEST_SKIP() << "this user can stop every process";
    EXPECT_EQ(script_stop({port_of(target)}), cli::kPermissionDenied);
    EXPECT_EQ(script_stop({"--pid", std::to_string(target.pid())}), cli::kPermissionDenied);
    EXPECT_TRUE(target.is_running());
}

#else

TEST_F(KillIntegration, StubbornProcessIsForcedOnlyAfterASecondYes) {
    HelperProcess target({"tcp", "127.0.0.1", "0", "--ignore-term"});
    // Shortens the five-second wait. This process never reacts to it anyway.
    sleep = [](milliseconds duration) { std::this_thread::sleep_for(duration / 20); };

    EXPECT_EQ(script({port_of(target), "--yes"}), cli::kFailure);
    EXPECT_TRUE(target.is_running());
    EXPECT_EQ(answer("y\nn\n", {port_of(target)}), cli::kFailure);
    EXPECT_TRUE(target.is_running());
    EXPECT_EQ(answer("y\ny\n", {port_of(target)}), cli::kSuccess);
    EXPECT_FALSE(target.is_running());
}

#endif

TEST_F(KillIntegration, SamePortAtAnotherAddressNeedsAChoice) {
    HelperProcess first({"tcp", "127.0.0.1", "0"});
    HelperProcess second({"tcp", "127.0.0.2", port_of(first)});

    EXPECT_EQ(script_stop({port_of(first)}), cli::kWrongUsage);
    EXPECT_TRUE(first.is_running());
    EXPECT_TRUE(second.is_running());

    EXPECT_EQ(answer(std::to_string(second.pid()) + "\ny\n", {port_of(first)}), cli::kFailure);
    EXPECT_TRUE(first.is_running());
    EXPECT_FALSE(second.is_running());
    EXPECT_THAT(err.str(), HasSubstr("TCP 127.0.0.1:" + port_of(first) + " is still in use"));
}

TEST_F(KillIntegration, ProcessThatExitsWhileAsking) {
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    const auto port = port_of(target);
    EXPECT_EQ(answer("y\n", {port}, [&] { target.stop(); }), cli::kSuccess);
    EXPECT_THAT(out.str(), HasSubstr("Port " + port + " is free."));
}

TEST_F(KillIntegration, NoticesARestart) {
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    const auto port = port_of(target);
    std::optional<HelperProcess> replacement;
    // The longest sleep is the one before the port is checked again.
    sleep = [&](milliseconds duration) {
        if (duration >= milliseconds(500)) {
            replacement.emplace(std::vector<std::string>{"tcp", "127.0.0.1", port});
        } else {
            real_sleep(duration);
        }
    };
    EXPECT_EQ(script_stop({port}), cli::kFailure);
    ASSERT_TRUE(replacement);
    EXPECT_TRUE(replacement->is_running());
    EXPECT_THAT(err.str(), HasSubstr("in use by PID " + std::to_string(replacement->pid())));
}

TEST_F(KillIntegration, RefusesToStopItself) {
    EXPECT_EQ(script({"--pid", std::to_string(platform->own_pid()), "--yes", "--force"}), cli::kFailure);
    EXPECT_THAT(err.str(), HasSubstr("Refusing to stop"));
}

#ifdef _WIN32

// Starts and ends a thread, and returns the ID that it had.
Pid use_one_id() {
    DWORD id = 0;
    const HANDLE thread =
        CreateThread(nullptr, 0, [](LPVOID) -> DWORD { return 0; }, nullptr, 0, &id);
    if (!thread) return 0;
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    return id;
}

// Starts a helper that gets this exact PID, which must be free. Processes and
// threads take their IDs from one queue of free IDs, and a freed ID goes to the
// back. Short threads move the queue along until the wanted ID is next. Other
// programs use the queue too, so this tries again, and returns null in the end.
std::unique_ptr<HelperProcess> start_with_pid(Pid pid) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::vector<Pid> history;
    Pid before = 0;  // The ID that came just before the wanted one last time.
    while (std::chrono::steady_clock::now() < deadline) {
        const Pid id = use_one_id();
        if (id == pid && !history.empty()) before = history.back();
        history.push_back(id);
        if (id != before || before == 0) continue;

        auto helper =
            std::make_unique<HelperProcess>(std::vector<std::string>{"tcp", "127.0.0.1", "0"});
        if (helper->pid() == pid) return helper;
    }
    return nullptr;
}

#else

// Linux gives the next process the PID after this one. Only privileged users can
// set it, and others find out when they write, not when they open the file.
bool set_last_pid(Pid pid) {
    std::ofstream file("/proc/sys/kernel/ns_last_pid");
    return static_cast<bool>(file << pid << std::flush);
}

// Starts a helper that gets this exact PID, which must be free. Other programs
// can take the PID first, so it tries again.
std::unique_ptr<HelperProcess> start_with_pid(Pid pid) {
    for (int attempt = 0; attempt < 50; ++attempt) {
        if (!set_last_pid(pid - 1)) return nullptr;
        auto helper =
            std::make_unique<HelperProcess>(std::vector<std::string>{"tcp", "127.0.0.1", "0"});
        if (helper->pid() == pid) return helper;
    }
    return nullptr;
}

#endif

TEST_F(KillIntegration, CancelsWhenThePidIsReusedWhileAsking) {
#ifndef _WIN32
    if (!set_last_pid(static_cast<Pid>(getpid()))) GTEST_SKIP() << "choosing a PID needs root";
#endif
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    const Pid pid = target.pid();
    const auto port = port_of(target);
    // Start times are counted in hundredths of a second.
    real_sleep(milliseconds(50));

    std::unique_ptr<HelperProcess> bystander;
    const int code = answer("y\n", {port}, [&] {
        target.stop();
        bystander = start_with_pid(pid);
    });
#ifdef _WIN32
    if (!bystander) GTEST_SKIP() << "Windows did not reuse the PID";
#endif
    ASSERT_NE(bystander, nullptr) << "could not reuse the PID";
    EXPECT_EQ(code, cli::kFailure);
    EXPECT_THAT(err.str(), HasSubstr("now belongs to another process"));
    EXPECT_TRUE(bystander->is_running());
}

#ifndef _WIN32

// Acts as the "nobody" user while it exists.
class WithoutPrivileges {
public:
    WithoutPrivileges() : ok_(setresgid(65534, 65534, 0) == 0 && setresuid(65534, 65534, 0) == 0) {}
    ~WithoutPrivileges() {
        // Carrying on as the wrong user would make later tests meaningless.
        if (setresuid(0, 0, 0) != 0 || setresgid(0, 0, 0) != 0) std::abort();
    }
    WithoutPrivileges(const WithoutPrivileges&) = delete;
    WithoutPrivileges& operator=(const WithoutPrivileges&) = delete;

    bool ok() const { return ok_; }

private:
    bool ok_;
};

TEST_F(KillIntegration, CannotStopAnotherUsersProcess) {
    if (geteuid() != 0) GTEST_SKIP() << "starting another user's process needs root";
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    {
        const WithoutPrivileges nobody;
        ASSERT_TRUE(nobody.ok());
        EXPECT_EQ(script({"--pid", std::to_string(target.pid()), "--yes"}),
                  cli::kPermissionDenied);
        EXPECT_THAT(err.str(), HasSubstr("could not stop"));
        // By port, the owner cannot even be found.
        EXPECT_EQ(script({port_of(target), "--yes", "--force"}), cli::kPermissionDenied);
        EXPECT_THAT(err.str(), HasSubstr("higher permissions"));
    }
    EXPECT_TRUE(target.is_running());
}

#endif

// Runs the real program with no terminal, as a script would.
int run_program(const std::string& args) {
    const std::string program = "\"" PORTFORMANCE_PATH "\" " + args;
#ifdef _WIN32
    // cmd removes the outer quotes.
    return std::system(("\"" + program + " <NUL >NUL 2>&1\"").c_str());
#else
    const int status = std::system((program + " </dev/null >/dev/null 2>&1").c_str());
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

TEST_F(KillIntegration, ProgramRefusesToRunWithoutATerminal) {
    HelperProcess target({"tcp", "127.0.0.1", "0"});
    EXPECT_EQ(run_program("kill " + port_of(target)), cli::kWrongUsage);
    EXPECT_TRUE(target.is_running());
    std::string stop = "kill " + port_of(target);
    for (const auto& flag : kScriptFlags) stop += " " + flag;
    EXPECT_EQ(run_program(stop), cli::kSuccess);
    EXPECT_FALSE(target.is_running());
    EXPECT_EQ(run_program(stop), cli::kNothingOnPort);
}

}  // namespace
}  // namespace portformance
