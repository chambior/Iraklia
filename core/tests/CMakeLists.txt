FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.7.1 GIT_SHALLOW ON)
FetchContent_MakeAvailable(Catch2)

add_executable(core_tests
    test_basics.cpp
    test_actions.cpp
    test_board.cpp
    test_combat.cpp
    test_creatures.cpp
    test_last_island.cpp
    test_legal.cpp
    test_metropolis.cpp
    test_moves.cpp
    test_cycle.cpp
    test_offerings.cpp
    test_rules.cpp
    test_trace.cpp
    test_undo.cpp)
target_link_libraries(core_tests PRIVATE iraklia_rules nlohmann_json::nlohmann_json Catch2::Catch2WithMain)
target_compile_definitions(core_tests PRIVATE
    MAPS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../server/src/iraklia/maps"
    DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    CLIENT_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../client/src")
iraklia_warnings(core_tests)
# Un seul test ctest : les noms accentués des cas Catch2 ne survivent pas à la ligne de commande
# Windows (catch_discover_tests les passe en argument). `core_tests --list-tests` les énumère.
add_test(NAME core COMMAND core_tests)
