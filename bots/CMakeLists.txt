# Bots d'Iraklia : joueurs automatiques au-dessus du cœur de règles, et l'arène qui les fait jouer
# les uns contre les autres.
#   cmake -S core -B build-core && cmake --build build-core --config Release --target iraklia-arena
#   build-core/bin/Release/iraklia-arena --games 200 --players 4 --bots heuristic,random,random,random

find_package(Threads REQUIRED)

add_library(iraklia_bots STATIC
    src/arena.cpp
    src/bots.cpp
    src/evaluation.cpp
    src/features.cpp
    src/moves.cpp
    src/offerings.cpp
    src/replay.cpp
    src/value_net.cpp
    src/view.cpp)
target_include_directories(iraklia_bots PUBLIC include)
target_link_libraries(iraklia_bots PUBLIC iraklia_rules Threads::Threads PRIVATE nlohmann_json::nlohmann_json)
iraklia_warnings(iraklia_bots)

add_executable(iraklia-arena src/arena_main.cpp)
target_link_libraries(iraklia-arena PRIVATE iraklia_bots nlohmann_json::nlohmann_json)
target_compile_definitions(iraklia-arena PRIVATE
    MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps")
iraklia_warnings(iraklia-arena)

add_executable(iraklia-tune src/tune_main.cpp)
target_link_libraries(iraklia-tune PRIVATE iraklia_bots nlohmann_json::nlohmann_json)
target_compile_definitions(iraklia-tune PRIVATE
    MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps")
iraklia_warnings(iraklia-tune)

add_executable(iraklia-selfplay src/selfplay_main.cpp)
target_link_libraries(iraklia-selfplay PRIVATE iraklia_bots nlohmann_json::nlohmann_json)
target_compile_definitions(iraklia-selfplay PRIVATE
    MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps")
iraklia_warnings(iraklia-selfplay)

add_executable(iraklia-review src/review_main.cpp)
target_link_libraries(iraklia-review PRIVATE iraklia_bots nlohmann_json::nlohmann_json)
target_compile_definitions(iraklia-review PRIVATE
    MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps")
iraklia_warnings(iraklia-review)

# Banc d'essai des mises : coût et choix d'une recherche à travers la phase d'offrandes.
add_executable(iraklia-bidlab src/bidlab_main.cpp)
target_link_libraries(iraklia-bidlab PRIVATE iraklia_bots nlohmann_json::nlohmann_json)
target_compile_definitions(iraklia-bidlab PRIVATE
    MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps")
iraklia_warnings(iraklia-bidlab)

# Cerveau du bot réseau (bots/tools/netbot.py fait la connexion au serveur).
add_executable(iraklia-netbot src/netbot_main.cpp)
target_link_libraries(iraklia-netbot PRIVATE iraklia_bots nlohmann_json::nlohmann_json)
iraklia_warnings(iraklia-netbot)

if(IRAKLIA_BUILD_TESTS)
    add_executable(bots_tests tests/test_bots.cpp)
    target_link_libraries(bots_tests PRIVATE iraklia_bots nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
    target_compile_definitions(bots_tests PRIVATE
        MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../server/src/iraklia/maps"
        WEIGHTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/weights"
        POSITIONS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data/positions")
    iraklia_warnings(bots_tests)
    add_test(NAME bots COMMAND bots_tests)
endif()
