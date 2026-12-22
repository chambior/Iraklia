cmake_minimum_required(VERSION 3.24)
project(IrakliaClient VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Version shown on the client's home screen. Empty: "Version de développement" (development version).
# The release CI takes it from the tag (v1.2.3 -> 1.2.3): -DIRAKLIA_VERSION=1.2.3
set(IRAKLIA_VERSION "" CACHE STRING "Client version (empty: development version)")

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Browser: same code, WebGL2 backend instead of SFML for rendering and the window.
if(EMSCRIPTEN)
    add_subdirectory(web)
    return()
endif()

# --- Dependencies (pinned versions) ---
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

# Windows: the Visual C++ runtime is linked statically (/MT), for the client and all its dependencies: the
# executable runs on its own, without msvcp140.dll or vcruntime140*.dll next to it.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)  # also for dependencies that ask for an old CMake version
    set(SFML_USE_STATIC_STD_LIBS ON CACHE BOOL "" FORCE)
endif()

FetchContent_Declare(SFML
    GIT_REPOSITORY https://github.com/SFML/SFML.git GIT_TAG 3.0.2 GIT_SHALLOW ON)
set(SFML_BUILD_AUDIO ON CACHE BOOL "" FORCE)  # sounds (1.0.6): miniaudio; ogg/vorbis/flac bundled by SFML on Windows, to install on Linux (README)
set(SFML_BUILD_NETWORK OFF CACHE BOOL "" FORCE)

FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.9 GIT_SHALLOW ON)
set(IMGUI_DIR ${CMAKE_BINARY_DIR}/_deps/imgui-src CACHE PATH "" FORCE)

FetchContent_Declare(ImGui-SFML
    GIT_REPOSITORY https://github.com/SFML/imgui-sfml.git GIT_TAG v3.0 GIT_SHALLOW ON)
set(IMGUI_SFML_FIND_SFML OFF CACHE BOOL "" FORCE)
set(IMGUI_SFML_IMGUI_DEAR_DIR ${IMGUI_DIR} CACHE PATH "" FORCE)

FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git GIT_TAG v3.11.3 GIT_SHALLOW ON)

FetchContent_Declare(IXWebSocket
    GIT_REPOSITORY https://github.com/machinezone/IXWebSocket.git GIT_TAG v11.4.6 GIT_SHALLOW ON)
set(USE_TLS OFF CACHE BOOL "" FORCE)   # TLS via a reverse proxy (wss) eventually; see docs/adr
set(USE_ZLIB OFF CACHE BOOL "" FORCE)  # no permessage-deflate for now

# Reads the release archives (zip, gzip) for the updates
FetchContent_Declare(miniz
    GIT_REPOSITORY https://github.com/richgel999/miniz.git GIT_TAG 3.0.2 GIT_SHALLOW ON)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(SFML imgui)
FetchContent_MakeAvailable(ImGui-SFML json IXWebSocket)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)  # miniz asks for a CMake older than CMake 4 accepts
FetchContent_MakeAvailable(miniz)
unset(CMAKE_POLICY_VERSION_MINIMUM)

# --- Protocol library (no graphics dependency, testable) ---
add_library(iraklia_core INTERFACE)
# `prices.hpp` comes from the rules core (header only: the client does not link the core)
target_include_directories(iraklia_core INTERFACE src ${CMAKE_CURRENT_SOURCE_DIR}/../core/include)
target_link_libraries(iraklia_core INTERFACE nlohmann_json::nlohmann_json)

# --- Game language (French / English): translation catalog, OS language ---
add_library(iraklia_i18n STATIC src/i18n.cpp)
target_include_directories(iraklia_i18n PUBLIC src)
if(MSVC)
    target_compile_options(iraklia_i18n PRIVATE /W4 /utf-8)
endif()
target_link_libraries(iraklia_core INTERFACE iraklia_i18n)

# --- Updates (docs/updates.md): library shared by the game and the updater, `iraklia-update` ---
# IRAKLIA_UPDATE_TEST: the releases come from a local server instead of GitHub. Never for a release.
option(IRAKLIA_UPDATE_TEST "Look for updates on a local test server (tools/update_test_server.py)" OFF)
function(iraklia_updater suffix)
    add_library(iraklia_updater${suffix} STATIC updater/archive.cpp updater/http.cpp updater/release.cpp updater/session.cpp
        updater/swap.cpp updater/system_linux.cpp updater/system_windows.cpp)
    target_include_directories(iraklia_updater${suffix} PUBLIC updater)
    target_link_libraries(iraklia_updater${suffix} PUBLIC miniz PRIVATE nlohmann_json::nlohmann_json)
    if(WIN32)
        target_link_libraries(iraklia_updater${suffix} PUBLIC winhttp shell32 advapi32)
    else()
        find_package(Threads REQUIRED)
        target_link_libraries(iraklia_updater${suffix} PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
    endif()
    add_executable(iraklia-update${suffix} WIN32 updater/updater_main.cpp)
    target_link_libraries(iraklia-update${suffix} PRIVATE iraklia_updater${suffix})
    if(WIN32)
        target_sources(iraklia-update${suffix} PRIVATE src/iraklia.rc)
    endif()
    foreach(t iraklia_updater${suffix} iraklia-update${suffix})
        if(MSVC)
            target_compile_options(${t} PRIVATE /W4 /utf-8)
        else()
            target_compile_options(${t} PRIVATE -Wall -Wextra)
        endif()
    endforeach()
endfunction()
iraklia_updater("")
if(IRAKLIA_UPDATE_TEST)
    message(WARNING "IRAKLIA_UPDATE_TEST: this build must not be published")
    target_compile_definitions(iraklia_updater PRIVATE IRAKLIA_UPDATE_TEST)
endif()

# --- Executable ---
add_executable(iraklia-client src/main.cpp src/net.cpp src/board_view.cpp src/track_view.cpp src/console.cpp src/notify.cpp src/audio.cpp)
target_compile_definitions(iraklia-client PRIVATE IRAKLIA_VERSION="${IRAKLIA_VERSION}")
target_link_libraries(iraklia-client PRIVATE
    iraklia_core SFML::Graphics SFML::Audio SFML::Window SFML::System ImGui-SFML::ImGui-SFML ixwebsocket iraklia_updater)
if(MSVC)
    target_compile_options(iraklia-client PRIVATE /W4 /utf-8)
endif()
if(WIN32)
    target_sources(iraklia-client PRIVATE src/iraklia.rc)  # executable icon (client/assets/icon)
endif()

# --- Tests ---
enable_testing()
add_executable(protocol_tests tests/protocol_tests.cpp)
target_link_libraries(protocol_tests PRIVATE iraklia_core)
add_test(NAME protocol COMMAND protocol_tests)

add_executable(i18n_tests tests/i18n_tests.cpp)
target_link_libraries(i18n_tests PRIVATE iraklia_i18n)
add_test(NAME i18n COMMAND i18n_tests)

# Every tr("...") / trf("...") text of the client has an English entry, with the same placeholders.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME i18n_catalog COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/check_i18n.py ${CMAKE_CURRENT_SOURCE_DIR}/src)
endif()

add_executable(board_tests tests/board_tests.cpp)
target_link_libraries(board_tests PRIVATE iraklia_core)
target_compile_definitions(board_tests PRIVATE
    MAP_2P="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps/2p.json"
    MAP_3P="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps/3p.json"
    MAP_5P="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps/5p.json")
add_test(NAME board COMMAND board_tests)

add_executable(update_tests tests/update_tests.cpp)
target_link_libraries(update_tests PRIVATE iraklia_updater)
if(MSVC)
    target_compile_options(update_tests PRIVATE /W4 /utf-8)
endif()
if(NOT IRAKLIA_UPDATE_TEST)
    add_test(NAME update COMMAND update_tests)
endif()

# A whole update against a local server: a second build of the updater, only for this test
iraklia_updater("-test")
target_compile_definitions(iraklia_updater-test PRIVATE IRAKLIA_UPDATE_TEST)
add_executable(update_fake_game tests/update_fake_game.cpp)
target_link_libraries(update_fake_game PRIVATE iraklia_updater-test)
if(Python3_Interpreter_FOUND)
    add_test(NAME update_e2e COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tests/update_e2e.py $<TARGET_FILE_DIR:update_fake_game>)
    set_tests_properties(update_e2e PROPERTIES TIMEOUT 300)
endif()

add_executable(user_dirs_tests tests/user_dirs_tests.cpp)
target_include_directories(user_dirs_tests PRIVATE src)
if(MSVC)
    target_compile_options(user_dirs_tests PRIVATE /W4 /utf-8)
endif()
add_test(NAME user_dirs COMMAND user_dirs_tests)

add_executable(game_view_tests tests/game_view_tests.cpp)
target_link_libraries(game_view_tests PRIVATE iraklia_core)
target_compile_definitions(game_view_tests PRIVATE
    STATE_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/state_p1.json")
add_test(NAME game_view COMMAND game_view_tests)

add_executable(actions_tests tests/actions_tests.cpp)
target_link_libraries(actions_tests PRIVATE iraklia_core)
target_compile_definitions(actions_tests PRIVATE
    ACTIONS_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/actions.json")
add_test(NAME actions COMMAND actions_tests)

add_executable(pathfinding_tests tests/pathfinding_tests.cpp)
target_link_libraries(pathfinding_tests PRIVATE iraklia_core)
target_compile_definitions(pathfinding_tests PRIVATE
    MAP_5P="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps/5p.json"
    STATE_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/state_p1.json"
    PATHS_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/paths.json")
add_test(NAME pathfinding COMMAND pathfinding_tests)

add_executable(track_tests tests/track_tests.cpp src/track_view.cpp src/board_view.cpp)
target_link_libraries(track_tests PRIVATE iraklia_core SFML::Graphics)
target_compile_definitions(track_tests PRIVATE
    STATE_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/state_p1.json"
    MAP_5P="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps/5p.json")
add_test(NAME track COMMAND track_tests)


add_executable(toasts_tests tests/toasts_tests.cpp)
target_include_directories(toasts_tests PRIVATE src)
add_test(NAME toasts COMMAND toasts_tests)

add_executable(quotes_tests tests/quotes_tests.cpp)
target_include_directories(quotes_tests PRIVATE src)
target_link_libraries(quotes_tests PRIVATE nlohmann_json::nlohmann_json iraklia_i18n)
add_test(NAME quotes COMMAND quotes_tests ${CMAKE_CURRENT_SOURCE_DIR}/assets/quotes.json)

add_executable(sound_tests tests/sound_tests.cpp)
target_include_directories(sound_tests PRIVATE src)
target_link_libraries(sound_tests PRIVATE nlohmann_json::nlohmann_json iraklia_i18n)
add_test(NAME sound COMMAND sound_tests)

add_executable(voices_tests tests/voices_tests.cpp)
target_link_libraries(voices_tests PRIVATE SFML::Audio)
add_test(NAME voices COMMAND voices_tests ${CMAKE_CURRENT_SOURCE_DIR}/assets/sounds/citations)

add_executable(creature_info_tests tests/creature_info_tests.cpp)
target_link_libraries(creature_info_tests PRIVATE iraklia_core)
add_test(NAME creature_info COMMAND creature_info_tests)

# Number check sheet (development tool, not a test): see tests/number_sheet.cpp
add_executable(number_sheet tests/number_sheet.cpp src/board_view.cpp)
target_link_libraries(number_sheet PRIVATE iraklia_core SFML::Graphics)

# Render probe (compared with the browser build: client/web/README.md)
add_executable(render_probe tests/render_probe.cpp)
target_link_libraries(render_probe PRIVATE SFML::Graphics)
