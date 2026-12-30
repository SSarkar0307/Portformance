# Portformance

A local terminal tool that shows which process is using a port, explains what
that process is, and stops it safely, on Windows, Linux and macOS.

**Status:** in development. The core is in place, and no commands are available
yet.

## Build

You need CMake 3.24 or later and a C++20 compiler. The first configure step
downloads the libraries.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

If the download fails with a certificate error, which can happen with the CMake
that ships with MinGW, point CMake at a certificate list. Git for Windows
includes one:

```sh
cmake -S . -B build -DCMAKE_TLS_CAINFO="C:/Program Files/Git/mingw64/etc/ssl/certs/ca-bundle.crt"
```
