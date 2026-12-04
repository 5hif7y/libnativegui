# libnativetui: double-buffered, diff-rendered ANSI terminal UI. Optional
# sub-library of libnativegui (NATIVEGUI_BUILD_TUI); its input side is
# libnativeueis (../ueis), which nativetui.h includes.
# Also builds on its own: cmake -S tui -B build-tui
cmake_minimum_required(VERSION 3.12)
project(libnativetui C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(NOT TARGET nativeueis)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../ueis ${CMAKE_CURRENT_BINARY_DIR}/ueis)
endif()

add_library(nativetui STATIC
    src/tui_core.c
    src/tui_render.c
)
target_include_directories(nativetui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(nativetui PUBLIC nativeueis)
if(WIN32)
    target_compile_definitions(nativetui PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
