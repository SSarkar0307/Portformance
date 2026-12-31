# `cpack` puts the program in one archive for each system, for example
# portformance-1.0.0-linux-x64.tar.gz.

# The licenses of the libraries inside the program ask for their text to come
# with it.
set(_licenses "${PROJECT_BINARY_DIR}/THIRD_PARTY_LICENSES.txt")
file(WRITE "${_licenses}" "Portformance includes these libraries.\n")
foreach(_library
    "CLI11|${cli11_SOURCE_DIR}/LICENSE"
    "JSON for Modern C++|${nlohmann_json_SOURCE_DIR}/LICENSE.MIT"
    "FTXUI|${ftxui_SOURCE_DIR}/LICENSE")
  string(REPLACE "|" ";" _library "${_library}")
  list(GET _library 0 _name)
  list(GET _library 1 _file)
  file(READ "${_file}" _text)
  file(APPEND "${_licenses}" "\n---- ${_name} ----\n\n${_text}")
endforeach()

install(TARGETS portformance RUNTIME DESTINATION .)
install(FILES README.md "${_licenses}" DESTINATION .)
install(FILES LICENSE DESTINATION . OPTIONAL)

string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _processor)
if(CMAKE_OSX_ARCHITECTURES MATCHES ";")
  set(_processor universal)
elseif(_processor MATCHES "^(x86_64|amd64)$")
  set(_processor x64)
elseif(_processor MATCHES "^(aarch64|arm64)$")
  set(_processor arm64)
endif()

set(CPACK_GENERATOR TGZ)
if(WIN32)
  set(_system windows)
  set(CPACK_GENERATOR ZIP)
elseif(APPLE)
  set(_system macos)
else()
  string(TOLOWER "${CMAKE_SYSTEM_NAME}" _system)
endif()
set(CPACK_PACKAGE_FILE_NAME "portformance-${PROJECT_VERSION}-${_system}-${_processor}")
# Leaves out debug names. macOS would then need the program signed again.
if(NOT APPLE)
  set(CPACK_STRIP_FILES ON)
endif()
set(CPACK_PACKAGE_DIRECTORY "${PROJECT_BINARY_DIR}/packages")
include(CPack)
