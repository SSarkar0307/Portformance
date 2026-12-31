cmake_minimum_required(VERSION 3.24)

project(portformance VERSION 0.1.0 LANGUAGES CXX)

option(PORTFORMANCE_BUILD_TESTS "Build the tests" ON)
option(PORTFORMANCE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
# Releases use this. It is off by default because some Linux systems do not
# install the static C++ library.
option(PORTFORMANCE_STATIC "Make a program that needs no other libraries" OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# MinGW programs otherwise need its runtime DLLs on PATH. macOS has the C++
# library built in, and does not allow static programs.
if(MINGW OR (PORTFORMANCE_STATIC AND CMAKE_SYSTEM_NAME STREQUAL "Linux"))
  add_link_options(-static)
elseif(PORTFORMANCE_STATIC AND MSVC)
  set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(WIN32)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
endif()

include(cmake/MinGWCertificates.cmake)
include(FetchContent)

FetchContent_Declare(CLI11
  URL https://github.com/CLIUtils/CLI11/archive/refs/tags/v2.7.2.tar.gz
  URL_HASH SHA256=46eef3101da70852ec7af026e09d485ccee81813331c8c6052d39344443b83da
  DOWNLOAD_EXTRACT_TIMESTAMP OFF
  SYSTEM)
FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP OFF
  SYSTEM)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(ftxui
  URL https://github.com/ArthurSonzogni/FTXUI/archive/refs/tags/v7.0.3.tar.gz
  URL_HASH SHA256=e7c62ffe19009759821b4f0f8df7f2a6fb83784c3a9f1477d81f56d3ee723c88
  DOWNLOAD_EXTRACT_TIMESTAMP OFF
  SYSTEM)
FetchContent_MakeAvailable(CLI11 nlohmann_json ftxui)

function(portformance_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    if(PORTFORMANCE_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    if(PORTFORMANCE_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endfunction()

# Everything except main() lives in a library so the tests can link to it.
add_library(portformance_lib STATIC
  src/cli/app.cpp
  src/cli/details.cpp
  src/cli/inspect_command.cpp
  src/cli/json.cpp
  src/cli/kill_command.cpp
  src/cli/ports_command.cpp
  src/cli/stop_process.cpp
  src/cli/text.cpp
  src/core/ports.cpp
  src/core/processes.cpp
  src/core/stop.cpp
  src/core/types.cpp
  src/platform/command_line.cpp
  src/tui/dashboard.cpp
  src/tui/port_list.cpp
  src/tui/process_tasks.cpp
  src/tui/run_dashboard.cpp
  src/tui/text_view.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(portformance_lib PRIVATE
    src/platform/linux/linux_platform.cpp
    src/platform/linux/proc_net.cpp
    src/platform/linux/proc_pid.cpp)
elseif(WIN32)
  target_sources(portformance_lib PRIVATE src/platform/windows/windows_platform.cpp)
  target_link_libraries(portformance_lib PRIVATE iphlpapi ws2_32)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(portformance_lib PRIVATE
    src/platform/macos/macos_platform.cpp
    src/platform/macos/parsing.cpp)
else()
  target_sources(portformance_lib PRIVATE src/platform/unsupported.cpp)
endif()
target_include_directories(portformance_lib PUBLIC src)
target_link_libraries(portformance_lib PRIVATE
  CLI11::CLI11 nlohmann_json::nlohmann_json ftxui::component)
target_compile_definitions(portformance_lib PRIVATE
  PORTFORMANCE_VERSION="${PROJECT_VERSION}")
portformance_warnings(portformance_lib)

add_executable(portformance src/main.cpp)
target_link_libraries(portformance PRIVATE portformance_lib)
portformance_warnings(portformance)

include(cmake/Package.cmake)

if(PORTFORMANCE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
