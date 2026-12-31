# Portformance

A local terminal tool that shows which process is using a port, explains what
that process is, and stops it safely, on Windows, Linux and macOS.

**Status:** in development. `ports`, `inspect` and `kill` work on Windows, Linux
and macOS, and so does the live dashboard.

## Dashboard

```sh
portformance
```

Shows every port in use and refreshes every 2 seconds, with the same process
kept selected. Use the arrow keys, Page Up, Page Down, Home and End to move,
`/` to search in every column, `Esc` to clear the search, and `Q` or Ctrl+C to quit.

`Enter` shows the details of the selected process, and `K` stops it. Stopping has
the same warnings, questions and checks as `kill`: only `Y` stops anything, and a
process that does not exit within 5 seconds is forced only after a second `Y`.

The dashboard adapts to the size of the window, down to 36 columns and 8 lines. It
puts the terminal back to normal when it ends, also after an error.

## List ports

```sh
portformance ports                    # every listening TCP and bound UDP port
portformance ports --port 4000        # filter by port
portformance ports --name node        # filter by part of the process name
portformance ports --protocol tcp --json
```

`--pid` filters by process ID, and filters can be combined. A port whose owner
cannot be read stays in the list, with the reason in place of the name. On Linux
and macOS, run it with `sudo` to see the owners of other users' ports.

## Inspect a process

```sh
portformance inspect 4000        # every process using port 4000
portformance inspect --pid 9132
portformance inspect 4000 --json
```

Shows the name, PID, executable, command line, parent process, working
directory, start time and ports. A field that cannot be read says why.

## Stop a process

```sh
portformance kill 4000           # shows the process, then asks before stopping it
portformance kill --pid 9132
portformance kill 4000 --yes     # for scripts: no questions
portformance kill 4000 --force   # end it at once, without asking it to exit
```

The process is asked to exit and has 5 seconds to do so. If it is still running,
you are asked again before it is forced to stop. Scripts need `--force --yes`
for a forced stop. When several processes share the port, you choose one, and a
script has to name it with `--pid`.

Windows has no general way to ask a program to exit, so every stop there is
forced. Portformance says so before it asks, and scripts always need
`--force --yes`.

Portformance refuses to stop itself and core system processes, and cancels if
the PID was taken over by another process in the meantime. Afterwards it checks
the port again. `kill` succeeds only when the port is free.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Success |
| 1 | Failure, or you cancelled |
| 2 | Wrong usage, or `kill` could not ask for confirmation |
| 3 | Nothing is using that port |
| 4 | Permission denied |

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
