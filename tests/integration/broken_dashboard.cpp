// Runs the dashboard on a system that fails, to check that the terminal is
// still restored. The first list works, so that the dashboard is on the screen.

#include <cstdio>
#include <stdexcept>

#include "platform/platform.hpp"
#include "tui/run_dashboard.hpp"

namespace {

using namespace portformance;

class BrokenPlatform final : public Platform {
public:
    Result<std::vector<Socket>> list_sockets() override {
        if (used_) throw std::runtime_error("broken on purpose");
        used_ = true;
        return std::vector<Socket>{};
    }
    Result<std::string> process_name(Pid) override { return Problem::Unavailable; }
    Result<ProcessInfo> process_info(Pid) override { return Problem::Unavailable; }
    Pid own_pid() override { return 1; }
    bool is_system_process(const ProcessInfo&) override { return false; }
    bool can_stop_politely() override { return false; }
    Result<std::unique_ptr<ProcessHandle>> open_process(Pid) override {
        return Problem::Unavailable;
    }

private:
    bool used_ = false;
};

}  // namespace

int main() {
    try {
        BrokenPlatform platform;
        return tui::run_dashboard(platform);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
}
