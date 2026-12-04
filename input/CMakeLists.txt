# libnativeueis: user-input event queue (NG_Event) with Win32 (window
# messages, console) and POSIX (terminal) backends. Optional sub-library of
# libnativegui (NATIVEGUI_BUILD_UEIS); libnativegui itself never links it.
# Also builds on its own: cmake -S ueis -B build-ueis
cmake_minimum_required(VERSION 3.12)
project(libnativeueis C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(nativeueis STATIC
    src/nui_input_queue.c
    src/nui_input_ansi.c
    src/nui_input_win32.c
    src/nui_input_posix.c
)
target_include_directories(nativeueis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(nativeueis PUBLIC user32)
    target_compile_definitions(nativeueis PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# Bridge to libnativegui's nui_evt_set_backend (include/ueis_gw.h), when
# built as part of libnativegui.
if(TARGET nativegui)
    add_library(nativeueis_gw STATIC src/nui_input_evt.c)
    target_link_libraries(nativeueis_gw PUBLIC nativeueis nativegui)
endif()

# Automated test (tests/nui_input_test.c: queue, terminal parser, backends and
# the GW bridge; prints "N checks, M failures", non-zero exit on failure).
# It needs the bridge, so it is built with libnativegui; on by default when
# libnativegui is the top-level project.
get_filename_component(NATIVEUEIS_PARENT_DIR ${CMAKE_CURRENT_SOURCE_DIR} DIRECTORY)
if(CMAKE_SOURCE_DIR STREQUAL NATIVEUEIS_PARENT_DIR)
    set(NATIVEUEIS_TESTS_DEFAULT ON)
else()
    set(NATIVEUEIS_TESTS_DEFAULT OFF)
endif()
option(NATIVEUEIS_BUILD_TESTS "Build the libnativeueis test (ueis/tests)" ${NATIVEUEIS_TESTS_DEFAULT})
if(NATIVEUEIS_BUILD_TESTS AND TARGET nativeueis_gw)
    enable_testing()
    add_executable(ueis_test tests/nui_input_test.c)
    target_link_libraries(ueis_test PRIVATE nativeueis_gw)
    add_test(NAME ueis_test COMMAND ueis_test)
endif()
