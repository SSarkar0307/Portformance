#ifdef _WIN32
#include <windows.h>

#include <io.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

#include <cstdio>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "cli/app.hpp"
#include "cli/exit_code.hpp"
#include "platform/platform.hpp"
#include "tui/run_dashboard.hpp"

namespace {

#ifdef _WIN32

// _isatty() is also true for NUL, where nobody can answer.
bool is_terminal(std::FILE* file) {
    DWORD mode = 0;
    return GetConsoleMode(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(file))), &mode) != 0;
}

// Shows names and paths in any language, and puts the user's settings back. That
// includes the ones that the dashboard library changes and leaves behind.
class Utf8Console {
public:
    Utf8Console() {
        has_mode_ = GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &output_mode_) != 0;
        SetConsoleOutputCP(CP_UTF8);
    }
    ~Utf8Console() {
        if (has_mode_) SetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), output_mode_);
        if (output_code_page_ != 0) SetConsoleOutputCP(output_code_page_);
        if (input_code_page_ != 0) SetConsoleCP(input_code_page_);
    }
    Utf8Console(const Utf8Console&) = delete;
    Utf8Console& operator=(const Utf8Console&) = delete;

private:
    UINT output_code_page_ = GetConsoleOutputCP();
    UINT input_code_page_ = GetConsoleCP();
    DWORD output_mode_ = 0;
    bool has_mode_ = false;
};

// argv loses characters that are not in the system's own code page.
std::vector<std::string> arguments(int, char**) {
    std::vector<std::string> args;
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) return args;
    for (int i = 1; i < count; ++i) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string text(static_cast<std::size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, text.data(), size, nullptr, nullptr);
        text.resize(text.find('\0'));
        args.push_back(std::move(text));
    }
    LocalFree(wide);
    return args;
}

#else

bool is_terminal(std::FILE* file) { return isatty(fileno(file)) != 0; }

struct Utf8Console {
    Utf8Console() {}
};

std::vector<std::string> arguments(int argc, char** argv) {
    return std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc);
}

#endif

}  // namespace

int main(int argc, char** argv) {
    try {
        const Utf8Console console;
        // Questions are only useful when the user can see and answer them.
        portformance::cli::Terminal terminal;
        if (is_terminal(stdin) && is_terminal(stdout)) {
            terminal.input = &std::cin;
            terminal.dashboard = portformance::tui::run_dashboard;
        }

        const auto platform = portformance::make_platform();
        const int code = portformance::cli::run(arguments(argc, argv), platform.get(), std::cout,
                                                std::cerr, terminal);
        std::cout.flush();
        return code;
    } catch (const std::exception& error) {
        std::cerr << "portformance: " << error.what() << '\n';
        return portformance::cli::kFailure;
    }
}
