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
# Text: FreeType (hinting, bitmap fonts) instead of stb_truetype behind the
# same GW_LoadFont / GW_DrawText* calls, plus HarfBuzz shaping (ligatures,
# GPOS kerning, marks) when NATIVEGUI_HARFBUZZ finds it. OFF: stb_truetype
# only, no dependencies. See README.
option(NATIVEGUI_FREETYPE "Draw text with FreeType (+ HarfBuzz) instead of stb_truetype" OFF)
set(NATIVEGUI_HARFBUZZ AUTO CACHE STRING "With NATIVEGUI_FREETYPE: shape text with HarfBuzz (AUTO = if found, ON, OFF)")
set_property(CACHE NATIVEGUI_HARFBUZZ PROPERTY STRINGS AUTO ON OFF)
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
    src/nui_gapbuf.c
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

# Optional FreeType (+ HarfBuzz) text backend (src/gw_text_ft.c).
if(NATIVEGUI_FREETYPE)
    find_package(Freetype REQUIRED)
    target_sources(nativegui PRIVATE src/gw_text_ft.c)
    target_compile_definitions(nativegui PRIVATE GW_USE_FREETYPE)
    target_link_libraries(nativegui PUBLIC Freetype::Freetype)
    set(_gw_hb "no")
    if(NOT NATIVEGUI_HARFBUZZ STREQUAL "OFF")
        # HarfBuzz ships a CMake package (harfbuzz::harfbuzz) on most
        # systems and in vcpkg; otherwise look for the header and library.
        find_package(harfbuzz CONFIG QUIET)
        if(NOT TARGET harfbuzz::harfbuzz)
            find_path(NATIVEGUI_HB_INCLUDE_DIR hb.h PATH_SUFFIXES harfbuzz)
            find_library(NATIVEGUI_HB_LIBRARY NAMES harfbuzz)
            if(NATIVEGUI_HB_INCLUDE_DIR AND NATIVEGUI_HB_LIBRARY)
                add_library(harfbuzz::harfbuzz UNKNOWN IMPORTED)
                set_target_properties(harfbuzz::harfbuzz PROPERTIES
                    IMPORTED_LOCATION "${NATIVEGUI_HB_LIBRARY}"
                    INTERFACE_INCLUDE_DIRECTORIES "${NATIVEGUI_HB_INCLUDE_DIR}")
            endif()
        endif()
        if(TARGET harfbuzz::harfbuzz)
            target_compile_definitions(nativegui PRIVATE GW_USE_HARFBUZZ)
            target_link_libraries(nativegui PUBLIC harfbuzz::harfbuzz)
            set(_gw_hb "yes")
        elseif(NATIVEGUI_HARFBUZZ STREQUAL "ON")
            message(FATAL_ERROR "NATIVEGUI_HARFBUZZ=ON but HarfBuzz was not found")
        endif()
    endif()
    message(STATUS "libnativegui text: FreeType ${FREETYPE_VERSION_STRING}, HarfBuzz shaping: ${_gw_hb}")
endif()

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

# ---------------------------------------------------------------------------
# nui_rhi (optional module, formerly IRenderer; include/nui_rhi.h and
# include/nui_rhi2d.h): a separate library on top of nativegui; the core
# library above does not change with these options. Its test and examples
# are example groups (examples/renderer/, examples/learnopengl/), built with
# the other examples.
# ---------------------------------------------------------------------------
option(NATIVEGUI_RENDERER "Build the nui_rhi module (target nui_rhi)" ON)
option(NATIVEGUI_RENDERER_GL1 "nui_rhi: OpenGL 1.x backend (Win32/WGL only)" OFF)

if(NATIVEGUI_RENDERER)
    add_library(nui_rhi STATIC
        src/rhi/nui_rhi_core.c
        src/rhi/nui_rhi_2d.c
        src/rhi/nui_rhi_software.c
    )
    target_include_directories(nui_rhi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/rhi)
    target_link_libraries(nui_rhi PUBLIC nativegui)
    if(NATIVEGUI_RENDERER_GL1)
        if(WIN32)
            target_sources(nui_rhi PRIVATE src/rhi/nui_rhi_gl1.c)
            target_compile_definitions(nui_rhi PUBLIC NATIVEGUI_RENDERER_GL1)
            target_link_libraries(nui_rhi PUBLIC opengl32)
        else()
            message(WARNING "NATIVEGUI_RENDERER_GL1: the OpenGL 1 backend is Win32-only (no GLX yet); "
                            "nui_rhi_create_device(win, NUI_RHI_BACKEND_OPENGL1) returns NULL here.")
        endif()
    endif()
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
    # Tests that show windows on screen (see the LABELS below). On Win32 the
    # built-in dialogs are the system ones and only gw_save_ext_test --native
    # (opt-in, not run by ctest) shows one; on X11 these map real windows.
    set(NATIVEGUI_VISIBLE_TESTS gw_dialog_test gw_save_ext_test)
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
            # "visible": the test maps windows on screen (dialogs, popup
            # menus, tray), so it shows up on the desktop (on WSLg too).
            # Every other test uses hidden windows or offscreen buffers.
            # Silent run: ctest -LE visible
            if(ex IN_LIST NATIVEGUI_VISIBLE_TESTS)
                set_tests_properties(${ex} PROPERTIES LABELS visible)
            else()
                set_tests_properties(${ex} PROPERTIES LABELS headless)
            endif()
        endif()
    endforeach()
    # Example groups with their own build (examples/<group>/CMakeLists.txt).
    file(GLOB NATIVEGUI_EXAMPLE_GROUPS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/examples/*/CMakeLists.txt)
    foreach(cm IN LISTS NATIVEGUI_EXAMPLE_GROUPS)
        get_filename_component(dir ${cm} DIRECTORY)
        add_subdirectory(${dir})
    endforeach()
endif()
