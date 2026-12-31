# Portformance

A local terminal tool that shows which process is using a port, explains what
that process is, and stops it safely, on Windows, Linux and macOS.

```console
$ portformance kill 4000
Name               node
PID                9132
Executable         /usr/bin/node
Command line       node server.js
Parent             8900 (bash)
Working directory  /home/sam/shop
Started            2026-12-31 09:14:02
Ports              TCP 127.0.0.1:4000

Stop PID 9132 (node)? [y/N] y
Asked PID 9132 (node) to exit. Waiting up to 5 seconds.
Stopped PID 9132 (node).
Port 4000 is free.
```

It is one file, and needs nothing else installed. It has no server, account or
usage tracking, and never uses the network.

- [Install](#install)
- [Dashboard](#dashboard)
- [List ports](#list-ports), [inspect a process](#inspect-a-process) and
  [stop a process](#stop-a-process)
- [Exit codes](#exit-codes)
- [Known limits](#known-limits)
- [Build](#build)

## Install

Download the file for your system from the
[latest release](https://github.com/SSarkar0307/Portformance/releases/latest).
The commands below are for version 1.0.0.

### Windows

Unpack `portformance-1.0.0-windows-x64.zip`, then run `portformance.exe` from a
terminal in that folder. To use it from any folder, run this once in PowerShell,
in the folder with the zip file, and open a new terminal:

```powershell
$folder = "$env:LOCALAPPDATA\Programs\Portformance"
Expand-Archive portformance-1.0.0-windows-x64.zip "$env:TEMP\portformance" -Force
New-Item -ItemType Directory -Force $folder | Out-Null
Copy-Item "$env:TEMP\portformance\*\*" $folder -Force
$path = [Environment]::GetEnvironmentVariable("Path", "User")
if ($path -notlike "*$folder*") {
    [Environment]::SetEnvironmentVariable("Path", "$path;$folder", "User")
}
```

The program is not signed, so Windows may say that it protected your PC. Choose
**More info**, then **Run anyway**.

### Linux

```sh
tar -xzf portformance-1.0.0-linux-x64.tar.gz
sudo install portformance-1.0.0-linux-x64/portformance /usr/local/bin/
```

This works on any 64-bit Intel or AMD distribution. On ARM, [build it](#build).

### macOS

```sh
tar -xzf portformance-1.0.0-macos-universal.tar.gz
xattr -d com.apple.quarantine portformance-1.0.0-macos-universal/portformance
sudo mkdir -p /usr/local/bin
sudo install portformance-1.0.0-macos-universal/portformance /usr/local/bin/
```

This works on Intel and Apple chips, from macOS 13.3. The program is not signed, so
macOS refuses to open it after a download with a browser. The `xattr` line allows
it. If that line says `No such xattr`, it was not needed.

### Check the download

Each release has a `SHA256SUMS.txt`. Compare its line for your file with the
output of `sha256sum FILE` on Linux, `shasum -a 256 FILE` on macOS, or
`Get-FileHash FILE` in PowerShell.

## Dashboard

```sh
portformance
```

Shows every port in use and refreshes every 2 seconds, with the same process
kept selected:

```text
PORTFORMANCE  3 ports                                    live, every 2s

  PORT  PROTO  PID   PROCESS      ADDRESS
> 3000  TCP    8214  next-server  0.0.0.0
  4000  TCP    9132  node         127.0.0.1
  5432  TCP    1450  postgres     127.0.0.1

Enter Inspect   K Stop   / Search   Q Quit
```

Use the arrow keys, Page Up, Page Down, Home and End to move,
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

## Known limits

- It lists ports that wait for traffic: listening TCP ports and bound UDP ports.
  It does not list the connections that a program has made.
- Without higher permissions, some details of other users' and system processes
  cannot be read, and those processes cannot be stopped. Portformance then says
  `permission denied`. Use `sudo`, or a terminal opened as administrator.
- On Windows every stop is forced, so the program cannot save its work.
- When Docker owns a port, Portformance warns you, but does not name the
  container. Use `docker ps` to find it, and `docker stop` to free the port.
- Containers and WSL have their own ports. Run Portformance inside them to see
  those.
- If a tool restarts the process, for example systemd or nodemon, the port is
  soon in use again. Portformance reports it, but you have to stop that tool.
- The PID and start time are checked again just before a stop. In theory, a PID
  could still be reused in the very short time in between.
- The downloads are not signed yet.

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

Add `-DPORTFORMANCE_STATIC=ON` to make a program that needs no other libraries,
as the downloads do. Then `cpack` in the `build` folder makes the package.

## License

[MIT](LICENSE). The downloads include the licenses of the libraries that
Portformance uses: [CLI11](https://github.com/CLIUtils/CLI11),
[JSON for Modern C++](https://github.com/nlohmann/json) and
[FTXUI](https://github.com/ArthurSonzogni/FTXUI).
