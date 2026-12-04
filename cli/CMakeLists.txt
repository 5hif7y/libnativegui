# nui_cli (module cli of libnativeui, split out of libnativetui): stateless
# terminal / CLI helpers (output buffer, ANSI and OSC 8 sequences, wcwidth,
# terminal size). Optional module of libnativegui (NATIVEGUI_BUILD_CLI; also
# pulled in by tui/, which is built on it). No dependencies beyond the OS.
# Also builds on its own: cmake -S cli -B build-cli
cmake_minimum_required(VERSION 3.12)
project(nui_cli C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(nui_cli STATIC
    src/nui_cli.c
)
target_include_directories(nui_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(WIN32)
    target_compile_definitions(nui_cli PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Automated test (tests/nui_cli_test.c: UTF-8, widths, buffers, ANSI and
# OSC 8 sequences; prints "N checks, M failures", non-zero exit on failure).
# On by default when cli/ or libnativegui is the top-level project.
get_filename_component(NUI_CLI_PARENT_DIR ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR OR CMAKE_SOURCE_DIR STREQUAL NUI_CLI_PARENT_DIR)
    set(NUI_CLI_TESTS_DEFAULT ON)
else()
    set(NUI_CLI_TESTS_DEFAULT OFF)
endif()
option(NUI_CLI_BUILD_TESTS "Build the nui_cli test (cli/tests)" ${NUI_CLI_TESTS_DEFAULT})
if(NUI_CLI_BUILD_TESTS)
    enable_testing()
    add_executable(nui_cli_test tests/nui_cli_test.c)
    target_link_libraries(nui_cli_test PRIVATE nui_cli)
    add_test(NAME nui_cli_test COMMAND nui_cli_test)
endif()
