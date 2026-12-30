# Portformance

A local terminal tool that shows which process is using a port, explains what
that process is, and stops it safely, on Windows, Linux and macOS.

**Status:** in development. `ports` and `inspect` work on Linux. Windows and
macOS build, but their commands are not available yet.

## List ports

```sh
portformance ports                    # every listening TCP and bound UDP port
portformance ports --port 4000        # filter by port
portformance ports --name node        # filter by part of the process name
portformance ports --protocol tcp --json
```

`--pid` filters by process ID, and filters can be combined. A port whose owner
cannot be read stays in the list, with the reason in place of the name.

## Inspect a process

```sh
portformance inspect 4000        # every process using port 4000
portformance inspect --pid 9132
portformance inspect 4000 --json
```

Shows the name, PID, executable, command line, parent process, working
directory, start time and ports. A field that cannot be read says why.

Exit codes: 0 success, 1 failure, 2 wrong usage, 3 nothing on that port, 4
permission denied.

## Build

You need CMake 3.24 or later and a C++20 compiler. The first configure step
downloads the libraries.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

On Windows with MinGW, also install Git for Windows. The CMake that ships with
MinGW has no certificate list for downloads, so the build uses Git's.
