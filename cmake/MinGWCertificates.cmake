# The CMake that ships inside MinGW has no certificate list, so every HTTPS
# download fails. Git for Windows includes a list, so use that one. Downloads
# are still verified. Other CMake builds use the system's certificates and are
# left alone, as is any setting the user has made.
if(NOT CMAKE_HOST_WIN32 OR DEFINED CMAKE_TLS_CAINFO OR DEFINED ENV{SSL_CERT_FILE})
  return()
endif()

get_filename_component(_cmake_dir "${CMAKE_COMMAND}" DIRECTORY)
if(NOT EXISTS "${_cmake_dir}/g++.exe")
  return()
endif()

find_package(Git QUIET)
if(GIT_FOUND)
  get_filename_component(_git_dir "${GIT_EXECUTABLE}" DIRECTORY)
  foreach(_prefix "${_git_dir}/../mingw64" "${_git_dir}/..")
    get_filename_component(_bundle "${_prefix}/etc/ssl/certs/ca-bundle.crt" ABSOLUTE)
    if(EXISTS "${_bundle}")
      set(CMAKE_TLS_CAINFO "${_bundle}")
      message(STATUS "Using Git's certificate list for downloads: ${_bundle}")
      return()
    endif()
  endforeach()
endif()

message(WARNING
  "This CMake has no certificate list, so downloads may fail. Install Git for "
  "Windows, or set CMAKE_TLS_CAINFO to a CA bundle file.")
