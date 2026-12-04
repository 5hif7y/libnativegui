# libnativetui: double-buffered, diff-rendered ANSI terminal UI. Optional
# sub-library of libnativegui (NATIVEGUI_BUILD_TUI); its input side is
# the input module nui_input (../input), which nativetui.h includes.
# Also builds on its own: cmake -S tui -B build-tui
cmake_minimum_required(VERSION 3.12)
project(libnativetui C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT TARGET nui_input)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../input ${CMAKE_CURRENT_BINARY_DIR}/input)
endif()

add_library(nativetui STATIC
    src/nui_tui_screen.c
    src/nui_tui_render.c
)
target_include_directories(nativetui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(nativetui PUBLIC nui_input)
if(WIN32)
    target_compile_definitions(nativetui PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Automated test (tests/nui_tui_test.c: headless grid, widths and ANSI output;
# prints "N checks, M failures", non-zero exit on failure). On by default
# when tui/ or libnativegui is the top-level project.
get_filename_component(NATIVETUI_PARENT_DIR ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR OR CMAKE_SOURCE_DIR STREQUAL NATIVETUI_PARENT_DIR)
    set(NATIVETUI_TESTS_DEFAULT ON)
else()
    set(NATIVETUI_TESTS_DEFAULT OFF)
endif()
option(NATIVETUI_BUILD_TESTS "Build the libnativetui test (tui/tests)" ${NATIVETUI_TESTS_DEFAULT})
if(NATIVETUI_BUILD_TESTS)
    enable_testing()
    add_executable(tui_test tests/nui_tui_test.c)
    target_link_libraries(tui_test PRIVATE nativetui)
    add_test(NAME tui_test COMMAND tui_test)
endif()
