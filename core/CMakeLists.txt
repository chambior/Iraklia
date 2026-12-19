cmake_minimum_required(VERSION 3.24)
project(IrakliaRules VERSION 0.0.1 LANGUAGES CXX)

# Iraklia rules core: a C++23 library with no graphics or network dependency.
#   cmake -S core -B build-core && cmake --build build-core --config Release
#   ctest --test-dir build-core -C Release

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    option(IRAKLIA_BUILD_TESTS "Build the core tests" ON)
else()
    option(IRAKLIA_BUILD_TESTS "Build the core tests" OFF)
endif()
option(IRAKLIA_WERROR "Treat warnings as errors" ON)
option(IRAKLIA_BUILD_PYTHON "Build the Python module (nanobind)" OFF)
option(IRAKLIA_BUILD_BOTS "Build the bots and the arena" ON)

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

if(NOT TARGET nlohmann_json::nlohmann_json)
    FetchContent_Declare(json
        GIT_REPOSITORY https://github.com/nlohmann/json.git GIT_TAG v3.11.3 GIT_SHALLOW ON)
    FetchContent_MakeAvailable(json)
endif()

function(iraklia_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        if(IRAKLIA_WERROR)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
        if(IRAKLIA_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

add_library(iraklia_rules STATIC
    src/board.cpp
    src/cycle.cpp
    src/engine.cpp
    src/json_io.cpp
    src/last_island.cpp
    src/legal.cpp
    src/queries.cpp
    src/rng.cpp
    src/types.cpp
    src/undo.cpp)
target_include_directories(iraklia_rules PUBLIC include)
target_link_libraries(iraklia_rules PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(iraklia_rules PUBLIC cxx_std_23)
set_target_properties(iraklia_rules PROPERTIES POSITION_INDEPENDENT_CODE ON)
iraklia_warnings(iraklia_rules)

if(PROJECT_IS_TOP_LEVEL)
    # Dev tool: replays a server game log (see core/tools/replay.cpp).
    add_executable(iraklia-replay tools/replay.cpp)
    target_link_libraries(iraklia-replay PRIVATE iraklia_rules nlohmann_json::nlohmann_json)
    iraklia_warnings(iraklia-replay)
endif()

if(IRAKLIA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(IRAKLIA_BUILD_PYTHON)
    add_subdirectory(../bindings bindings)
endif()

if(IRAKLIA_BUILD_BOTS)
    add_subdirectory(../bots bots)
endif()
