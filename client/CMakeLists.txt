cmake_minimum_required(VERSION 3.24)
project(IrakliaClient VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# Version shown on the client's home screen. Empty: "Version de développement". The release CI takes it
# from the tag (v1.2.3 -> 1.2.3): -DIRAKLIA_VERSION=1.2.3
set(IRAKLIA_VERSION "" CACHE STRING "Client version (empty: development version)")

include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Navigateur : même code, backend WebGL2 à la place de SFML pour le rendu et la fenêtre.
if(EMSCRIPTEN)
    add_subdirectory(web)
    return()
endif()

# --- Dépendances (versions épinglées) ---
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
set(SFML_BUILD_AUDIO ON CACHE BOOL "" FORCE)  # sons (1.0.6) : miniaudio ; ogg/vorbis/flac fournis par SFML sous Windows, à installer sous Linux (README)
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
set(USE_TLS OFF CACHE BOOL "" FORCE)   # TLS via reverse proxy (wss) à terme ; voir docs/adr
set(USE_ZLIB OFF CACHE BOOL "" FORCE)  # pas de permessage-deflate pour l'instant

FetchContent_MakeAvailable(SFML imgui)
FetchContent_MakeAvailable(ImGui-SFML json IXWebSocket)

# --- Bibliothèque protocole (sans dépendance graphique, testable) ---
add_library(iraklia_core INTERFACE)
# `prices.hpp` vient du cœur de règles (en-tête seul : le client ne lie pas le cœur)
target_include_directories(iraklia_core INTERFACE src ${CMAKE_CURRENT_SOURCE_DIR}/../core/include)
target_link_libraries(iraklia_core INTERFACE nlohmann_json::nlohmann_json)

# --- Exécutable ---
add_executable(iraklia-client src/main.cpp src/net.cpp src/board_view.cpp src/track_view.cpp src/console.cpp src/notify.cpp src/audio.cpp)
target_compile_definitions(iraklia-client PRIVATE IRAKLIA_VERSION="${IRAKLIA_VERSION}")
target_link_libraries(iraklia-client PRIVATE
    iraklia_core SFML::Graphics SFML::Audio SFML::Window SFML::System ImGui-SFML::ImGui-SFML ixwebsocket)
if(MSVC)
    target_compile_options(iraklia-client PRIVATE /W4 /utf-8)
endif()
if(WIN32)
    target_sources(iraklia-client PRIVATE src/iraklia.rc)  # icône de l'exécutable (client/assets/icon)
endif()

# --- Tests ---
enable_testing()
add_executable(protocol_tests tests/protocol_tests.cpp)
target_link_libraries(protocol_tests PRIVATE iraklia_core)
add_test(NAME protocol COMMAND protocol_tests)

add_executable(board_tests tests/board_tests.cpp)
target_link_libraries(board_tests PRIVATE iraklia_core)
target_compile_definitions(board_tests PRIVATE
    MAP_5P="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps/5p.json")
add_test(NAME board COMMAND board_tests)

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
target_link_libraries(quotes_tests PRIVATE nlohmann_json::nlohmann_json)
add_test(NAME quotes COMMAND quotes_tests ${CMAKE_CURRENT_SOURCE_DIR}/assets/quotes.json)

add_executable(sound_tests tests/sound_tests.cpp)
target_include_directories(sound_tests PRIVATE src)
target_link_libraries(sound_tests PRIVATE nlohmann_json::nlohmann_json)
add_test(NAME sound COMMAND sound_tests)

add_executable(voices_tests tests/voices_tests.cpp)
target_link_libraries(voices_tests PRIVATE SFML::Audio)
add_test(NAME voices COMMAND voices_tests ${CMAKE_CURRENT_SOURCE_DIR}/assets/sounds/citations)

add_executable(creature_info_tests tests/creature_info_tests.cpp)
target_link_libraries(creature_info_tests PRIVATE iraklia_core)
add_test(NAME creature_info COMMAND creature_info_tests)

# Planche de contrôle des nombres (outil de développement, pas un test) : voir tests/number_sheet.cpp
add_executable(number_sheet tests/number_sheet.cpp src/board_view.cpp)
target_link_libraries(number_sheet PRIVATE iraklia_core SFML::Graphics)

# Sonde de rendu (comparée à la version navigateur : client/web/README.md)
add_executable(render_probe tests/render_probe.cpp)
target_link_libraries(render_probe PRIVATE SFML::Graphics)
