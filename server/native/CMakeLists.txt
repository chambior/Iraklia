cmake_minimum_required(VERSION 3.24)
project(IrakliaServer LANGUAGES CXX C)

# Iraklia server in C++ (docs/server.md): one executable, maps included, no Python.
#   cmake -S server/native -B build-server && cmake --build build-server --config Release
#   ctest --test-dir build-server -C Release

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(IRAKLIA_VERSION "" CACHE STRING "Server version (empty: development version, never updates itself)")
option(IRAKLIA_UPDATE_TEST "Look for updates on a local test server" OFF)

if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
endif()

include(FetchContent)
FetchContent_Declare(miniz GIT_REPOSITORY https://github.com/richgel999/miniz.git GIT_TAG 3.0.2 GIT_SHALLOW ON)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_MakeAvailable(miniz)
unset(CMAKE_POLICY_VERSION_MINIMUM)

set(IRAKLIA_BUILD_BOTS OFF CACHE BOOL "" FORCE)
add_subdirectory(../../core core)  # rules, and nlohmann_json

include(../../client/updater/updater.cmake)
iraklia_updater_library("")

# The maps, in the executable
set(maps_cpp ${CMAKE_BINARY_DIR}/maps.cpp)
set(maps "#include \"maps.hpp\"\nnamespace iraklia::server {\nconst std::map<int, std::string>& map_files() {\n    static const std::map<int, std::string> files{\n")
foreach(n 2 3 4 5)
    set(file ${CMAKE_CURRENT_SOURCE_DIR}/../src/iraklia/maps/${n}p.json)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
    file(READ ${file} text)
    string(APPEND maps "        {${n}, R\"map(${text})map\"},\n")
endforeach()
file(CONFIGURE OUTPUT ${maps_cpp} CONTENT "${maps}    };\n    return files;\n}\n}\n" @ONLY)

add_library(iraklia_server STATIC ${maps_cpp} src/gamelog.cpp src/hub.cpp src/lobby.cpp src/log.cpp src/net.cpp
    src/protocol.cpp src/text.cpp src/update.cpp src/websocket.cpp)
target_include_directories(iraklia_server PUBLIC src)
target_link_libraries(iraklia_server PUBLIC iraklia_rules nlohmann_json::nlohmann_json PRIVATE iraklia_updater)
target_compile_definitions(iraklia_server PRIVATE IRAKLIA_VERSION="${IRAKLIA_VERSION}")
if(WIN32)
    target_link_libraries(iraklia_server PUBLIC ws2_32)
endif()
iraklia_warnings(iraklia_server)

add_executable(iraklia-server src/main.cpp)
target_link_libraries(iraklia-server PRIVATE iraklia_server)
target_compile_definitions(iraklia-server PRIVATE IRAKLIA_VERSION="${IRAKLIA_VERSION}")
iraklia_warnings(iraklia-server)
if(WIN32)
    target_sources(iraklia-server PRIVATE ../../client/src/iraklia.rc)
endif()
if(IRAKLIA_UPDATE_TEST)
    message(WARNING "IRAKLIA_UPDATE_TEST: this build must not be published")
    target_compile_definitions(iraklia_updater PRIVATE IRAKLIA_UPDATE_TEST)
endif()

enable_testing()
add_executable(server_tests tests/server_tests.cpp)
target_link_libraries(server_tests PRIVATE iraklia_server)
iraklia_warnings(server_tests)
add_test(NAME server COMMAND server_tests)
