set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

FetchContent_Declare(googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.18.0.tar.gz
  URL_HASH SHA256=6e3191c1455468b3fc35a417fb565c1c5071aee1b7e7f85e30cf48a98d37d8b5
  DOWNLOAD_EXTRACT_TIMESTAMP OFF
  SYSTEM)
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

add_executable(unit_tests
  unit/app_test.cpp
  unit/command_line_test.cpp
  unit/dashboard_test.cpp
  unit/inspect_command_test.cpp
  unit/kill_command_test.cpp
  unit/port_list_test.cpp
  unit/ports_command_test.cpp
  unit/ports_test.cpp
  unit/process_tasks_test.cpp
  unit/processes_test.cpp
  unit/stop_test.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(unit_tests PRIVATE
    unit/linux_proc_net_test.cpp
    unit/linux_proc_pid_test.cpp)
elseif(WIN32)
  target_sources(unit_tests PRIVATE unit/windows_platform_test.cpp)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  target_sources(unit_tests PRIVATE unit/macos_parsing_test.cpp)
endif()
target_include_directories(unit_tests PRIVATE . unit)
target_link_libraries(unit_tests PRIVATE
  portformance_lib GTest::gmock_main nlohmann_json::nlohmann_json ftxui::component)
portformance_warnings(unit_tests)
gtest_discover_tests(unit_tests DISCOVERY_TIMEOUT 60)

# These run against the real operating system.
if(CMAKE_SYSTEM_NAME MATCHES "^(Linux|Darwin|Windows)$")
  add_executable(port_helper integration/port_helper.cpp)
  portformance_warnings(port_helper)

  add_executable(integration_tests
    integration/inspect_test.cpp
    integration/kill_test.cpp
    integration/stop_test.cpp)
  # A dashboard on a system where reading the ports fails with an exception.
  add_executable(broken_dashboard integration/broken_dashboard.cpp)
  target_link_libraries(broken_dashboard PRIVATE portformance_lib)
  portformance_warnings(broken_dashboard)
  if(WIN32)
    target_link_libraries(port_helper PRIVATE ws2_32 advapi32)
    target_sources(integration_tests PRIVATE integration/helper_process_windows.cpp)
  else()
    target_sources(integration_tests PRIVATE
      integration/dashboard_test.cpp
      integration/helper_process_posix.cpp)
  endif()
  target_include_directories(integration_tests PRIVATE .)
  add_dependencies(integration_tests broken_dashboard port_helper portformance)
  target_compile_definitions(integration_tests PRIVATE
    BROKEN_DASHBOARD_PATH="$<TARGET_FILE:broken_dashboard>"
    PORT_HELPER_PATH="$<TARGET_FILE:port_helper>"
    PORTFORMANCE_PATH="$<TARGET_FILE:portformance>")
  target_link_libraries(integration_tests PRIVATE portformance_lib GTest::gmock_main)
  portformance_warnings(integration_tests)
  gtest_discover_tests(integration_tests DISCOVERY_TIMEOUT 60 PROPERTIES TIMEOUT 60)
endif()
