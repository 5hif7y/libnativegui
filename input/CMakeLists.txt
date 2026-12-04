# nui_input, the input module (formerly libnativeueis): user-input event
# queue (NuiInputEvent) with Win32 (window messages, console) and POSIX
# (terminal) backends. Optional module of libnativegui
# (NATIVEGUI_BUILD_INPUT); libnativegui itself never links it.
# Also builds on its own: cmake -S input -B build-input
cmake_minimum_required(VERSION 3.12)
project(nui_input C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(nui_input STATIC
    src/nui_input_queue.c
    src/nui_input_ansi.c
    src/nui_input_win32.c
    src/nui_input_posix.c
)
target_include_directories(nui_input PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(nui_input PUBLIC user32)
    target_compile_definitions(nui_input PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Bridge to the event loop (include/nui_input_evt.h: nui_input_evt_backend
# fills a NuiEventBackend for nui_evt_set_backend), when built as part of
# libnativegui.
if(TARGET nativegui)
    add_library(nui_input_evt_backend STATIC src/nui_input_evt.c)
    target_link_libraries(nui_input_evt_backend PUBLIC nui_input nativegui)
endif()

# Automated test (tests/nui_input_test.c: queue, terminal parser, backends and
# the GW bridge; prints "N checks, M failures", non-zero exit on failure).
# It needs the bridge, so it is built with libnativegui; on by default when
# libnativegui is the top-level project.
get_filename_component(NUI_INPUT_PARENT_DIR ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
if(CMAKE_SOURCE_DIR STREQUAL NUI_INPUT_PARENT_DIR)
    set(NUI_INPUT_TESTS_DEFAULT ON)
else()
    set(NUI_INPUT_TESTS_DEFAULT OFF)
endif()
option(NUI_INPUT_BUILD_TESTS "Build the nui_input test (input/tests)" ${NUI_INPUT_TESTS_DEFAULT})
if(NUI_INPUT_BUILD_TESTS AND TARGET nui_input_evt_backend)
    enable_testing()
    add_executable(nui_input_test tests/nui_input_test.c)
    target_link_libraries(nui_input_test PRIVATE nui_input_evt_backend)
    add_test(NAME nui_input_test COMMAND nui_input_test)
endif()
