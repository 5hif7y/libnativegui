cmake_minimum_required(VERSION 3.12)
# MSVC: NATIVEGUI_STATIC_CRT=ON builds against the static C runtime (/MT),
# which is what Odin (and other static-CRT callers) link; default is CMake's
# dynamic /MD. Needs CMake >= 3.15 (policy CMP0091).
if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()
option(NATIVEGUI_STATIC_CRT "MSVC: link the static C runtime (/MT)" OFF)
# X11: use MessageBox-X11 and sofd (x_fib) for GW_ShowMessageBox and the file
# dialogs instead of the built-in ones (gw_x11_dialogs.c). They are not in
# this repository: link them yourself when ON.
option(NATIVEGUI_X11_DIALOGS "X11: external MessageBox-X11 + sofd dialogs" OFF)
if(NATIVEGUI_STATIC_CRT)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
project(libnativegui C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Common library source files
set(COMMON_SOURCES
    src/antialiasing.c
    src/gw_draw.c
    src/nui_evt_backend.c
    src/gw_shapes.c
    src/gw_ui.c
)

# Wagner's library source files
set(WAGNER_SOURCES
    src/analyse.c
    src/color.c
    src/contour.c
    src/cobject3d.c
    src/draw2dgraph.c
    src/draw3dcontour.c
    src/draw3dgraph.c
    src/fftn.c
    src/freedraw.c
    src/graph.c
    src/koord.c
    src/koord2d.c
    src/koord3d.c
    src/menu.c
    src/mydraw.c
    src/mydraw_2d.c
    src/mygraph.c
    src/myrand.c
    src/neuzeichnen.c
    src/objects3d.c
    src/tfield.c
    src/ufield.c
    src/vector.c
    src/view3d.c
)

# Platform-dependent source files and libraries
if(WIN32)
    set(PLATFORM_SOURCES
        src/gw_win32.c
        src/gw_win32_ext.c
    )
    set(PLATFORM_LIBS
        user32
        gdi32
        comdlg32
        shell32
    )
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES _WIN32)
else()
    set(PLATFORM_SOURCES
        src/gw_x11.c
        src/gw_x11_ext.c
        src/gw_x11_dialogs.c
    )
    find_package(X11 REQUIRED)
    set(PLATFORM_LIBS
        ${X11_LIBRARIES}
        m # Math library for Unix-like OS
    )
    include_directories(${X11_INCLUDE_DIR})
    if(NATIVEGUI_X11_DIALOGS)
        add_compile_definitions(GW_X11_EXTERNAL_DIALOGS)
    endif()
endif()

# Define the static library target
add_library(nativegui STATIC ${COMMON_SOURCES} ${WAGNER_SOURCES} ${PLATFORM_SOURCES})

# Include directories
target_include_directories(nativegui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

# Link libraries
target_link_libraries(nativegui PUBLIC ${PLATFORM_LIBS})

# Input module (input/, formerly libnativeueis in ueis/): optional
# input-event library, its own target (nui_input; the bridge to the event
# loop is nui_input_evt_backend). libnativegui does not depend on it. ON by
# default: it has no dependencies beyond the C library and the OS, and
# building it keeps it compiling; turn it off when embedding libnativegui
# alone. NATIVEGUI_BUILD_UEIS, the option's name before the nui_ rename, is
# still honoured when set to OFF (its only use), with a deprecation warning.
option(NATIVEGUI_BUILD_INPUT "Build the optional input module (input/, target nui_input; formerly libnativeueis)" ON)
if(DEFINED NATIVEGUI_BUILD_UEIS AND NOT NATIVEGUI_BUILD_UEIS)
    message(DEPRECATION "NATIVEGUI_BUILD_UEIS is deprecated: use NATIVEGUI_BUILD_INPUT=OFF")
    set(NATIVEGUI_BUILD_INPUT OFF)
endif()
if(NATIVEGUI_BUILD_INPUT)
    add_subdirectory(input)
endif()

# CLI module (cli/, split out of libnativetui): stateless terminal / CLI
# helpers (output buffer, ANSI and OSC 8 sequences, wcwidth, terminal size),
# its own target (nui_cli). ON by default: no dependencies beyond the OS.
# tui/ is built on it and pulls it in when this is off.
option(NATIVEGUI_BUILD_CLI "Build the optional cli module (cli/, target nui_cli)" ON)
if(NATIVEGUI_BUILD_CLI)
    add_subdirectory(cli)
endif()

# TUI module (tui/, formerly libnativetui): optional terminal UI renderer,
# its own target (nui_tui), on nui_cli and the input module nui_input
# (pulled in by tui/ if NATIVEGUI_BUILD_CLI or NATIVEGUI_BUILD_INPUT is
# off). ON by default, like input/: no dependencies beyond the OS. Its demos
# are the example group examples/tui/.
option(NATIVEGUI_BUILD_TUI "Build the optional tui module (tui/, target nui_tui; formerly libnativetui)" ON)
if(NATIVEGUI_BUILD_TUI)
    add_subdirectory(tui)
endif()

# Examples: automated tests (examples/gw_*_test.c; each prints "N checks,
# M failures" and exits non-zero on a failure; on X11 they need a display)
# and interactive demos (the other examples/*.c), plus every examples/<group>/
# with its own CMakeLists.txt. Found by glob, so a branch
# that adds a test or demo only adds its file. On by default only when this
# is the top-level project, so add_subdirectory users are not affected.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(NATIVEGUI_EXAMPLES_DEFAULT ON)
else()
    set(NATIVEGUI_EXAMPLES_DEFAULT OFF)
endif()
option(NATIVEGUI_BUILD_EXAMPLES "Build examples/ (demos and automated tests)" ${NATIVEGUI_EXAMPLES_DEFAULT})
if(NATIVEGUI_BUILD_EXAMPLES)
    find_package(Threads)
    enable_testing()
    file(GLOB NATIVEGUI_EXAMPLE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/examples/*.c)
    foreach(src IN LISTS NATIVEGUI_EXAMPLE_SOURCES)
        get_filename_component(ex ${src} NAME_WE)
        add_executable(${ex} ${src})
        target_include_directories(${ex} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(${ex} PRIVATE nativegui)
        if(Threads_FOUND)
            target_link_libraries(${ex} PRIVATE Threads::Threads)
        endif()
        if(ex MATCHES "_test$")
            add_test(NAME ${ex} COMMAND ${ex})
        endif()
    endforeach()
    # Example groups with their own build (examples/<group>/CMakeLists.txt).
    file(GLOB NATIVEGUI_EXAMPLE_GROUPS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/examples/*/CMakeLists.txt)
    foreach(cm IN LISTS NATIVEGUI_EXAMPLE_GROUPS)
        get_filename_component(dir ${cm} DIRECTORY)
        add_subdirectory(${dir})
    endforeach()
endif()
