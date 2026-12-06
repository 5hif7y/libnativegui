# nui_tui, the tui module (formerly libnativetui): double-buffered,
# diff-rendered ANSI terminal UI. Optional module of libnativegui
# (NATIVEGUI_BUILD_TUI). Built on the cli module nui_cli (../cli: buffers,
# ANSI sequences, widths); its input side is the input module nui_input
# (../input). nui_tui.h includes both.
# Also builds on its own: cmake -S tui -B build-tui
cmake_minimum_required(VERSION 3.12)
project(nui_tui C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT TARGET nui_cli)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../cli ${CMAKE_CURRENT_BINARY_DIR}/cli)
endif()
if(NOT TARGET nui_input)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../input ${CMAKE_CURRENT_BINARY_DIR}/input)
endif()

add_library(nui_tui STATIC
    src/nui_tui_screen.c
    src/nui_tui_render.c
    src/nui_tui_ansi.c
)
target_include_directories(nui_tui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(nui_tui PUBLIC nui_cli nui_input)
if(WIN32)
    target_compile_definitions(nui_tui PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Automated test (tests/nui_tui_test.c: headless grid and renderer output;
# prints "N checks, M failures", non-zero exit on failure). On by default
# when tui/ or libnativegui is the top-level project.
get_filename_component(NUI_TUI_PARENT_DIR ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR OR CMAKE_SOURCE_DIR STREQUAL NUI_TUI_PARENT_DIR)
    set(NUI_TUI_TESTS_DEFAULT ON)
else()
    set(NUI_TUI_TESTS_DEFAULT OFF)
endif()
option(NUI_TUI_BUILD_TESTS "Build the nui_tui test (tui/tests)" ${NUI_TUI_TESTS_DEFAULT})
if(NUI_TUI_BUILD_TESTS)
    enable_testing()
    add_executable(nui_tui_test tests/nui_tui_test.c)
    target_link_libraries(nui_tui_test PRIVATE nui_tui)
    add_test(NAME nui_tui_test COMMAND nui_tui_test)
endif()
