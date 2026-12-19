# Python module `iraklia_core` (nanobind) on top of the rules core.
#   cmake -S core -B build-core -DIRAKLIA_BUILD_PYTHON=ON -DPython_EXECUTABLE=<venv python>

find_package(Python 3.11 REQUIRED COMPONENTS Interpreter Development.Module)
execute_process(
    COMMAND "${Python_EXECUTABLE}" -m nanobind --cmake_dir
    OUTPUT_VARIABLE nanobind_ROOT OUTPUT_STRIP_TRAILING_WHITESPACE)
find_package(nanobind CONFIG REQUIRED)

nanobind_add_module(iraklia_core NB_STATIC STABLE_ABI module.cpp)
target_link_libraries(iraklia_core PRIVATE iraklia_rules nlohmann_json::nlohmann_json)
# The nanobind and Python headers are not ours: -Wshadow and -Werror fail on them
# (shadowing, redefined macros). So under GCC/Clang we keep -Wall -Wextra without -Werror.
if(MSVC)
    iraklia_warnings(iraklia_core)
else()
    target_compile_options(iraklia_core PRIVATE -Wall -Wextra)
endif()
