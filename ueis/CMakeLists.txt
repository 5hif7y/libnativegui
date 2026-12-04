# libnativeueis: user-input event queue (NG_Event) with Win32 (window
# messages, console) and POSIX (terminal) backends. Optional sub-library of
# libnativegui (NATIVEGUI_BUILD_UEIS); libnativegui itself never links it.
# Also builds on its own: cmake -S ueis -B build-ueis
cmake_minimum_required(VERSION 3.12)
project(libnativeueis C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(nativeueis STATIC
    src/ueis_queue.c
    src/backend_win32.c
    src/backend_posix.c
)
target_include_directories(nativeueis PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(nativeueis PUBLIC user32)
    target_compile_definitions(nativeueis PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
