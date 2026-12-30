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
  unit/ports_command_test.cpp
  unit/ports_test.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(unit_tests PRIVATE unit/linux_proc_net_test.cpp)
endif()
target_include_directories(unit_tests PRIVATE unit)
target_link_libraries(unit_tests PRIVATE portformance_lib GTest::gmock_main nlohmann_json::nlohmann_json)
portformance_warnings(unit_tests)
gtest_discover_tests(unit_tests DISCOVERY_TIMEOUT 60)
