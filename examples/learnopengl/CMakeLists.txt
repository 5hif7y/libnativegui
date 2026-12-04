# learnopengl-style examples on IRenderer (see README.md). An example group:
# added by the examples build with the other examples/<group>/ directories.
#
# nativegui_renderer may be defined after this directory is added, so test
# the option (set on the command line) instead of the target.
option(NATIVEGUI_EXAMPLES_LEARNOPENGL "Build the learnopengl-style IRenderer examples" ON)
set(NATIVEGUI_CGLM_DIR "" CACHE PATH
    "learnopengl examples: cglm checkout or include dir; empty = bundled cglm-compatible maths")
if(NOT NATIVEGUI_EXAMPLES_LEARNOPENGL OR (DEFINED NATIVEGUI_RENDERER AND NOT NATIVEGUI_RENDERER))
    return()
endif()

set(LOGL_EXAMPLES
    2D_01_hello_window
    2D_02_hello_triangle
    2D_03_hello_rectangle
    2D_04_breakout_level
    2D_05_breakout_paddle_ball
    3D_01_coordinate_systems
    3D_02_camera
)

# Maths for the 3D examples: cglm when NATIVEGUI_CGLM_DIR points to it
# (either the cglm checkout or its include/ directory), otherwise the small
# cglm-compatible fallback in common/logl_math.h.
set(LOGL_CGLM_INCLUDE "")
if(NATIVEGUI_CGLM_DIR)
    if(EXISTS "${NATIVEGUI_CGLM_DIR}/cglm/cglm.h")
        set(LOGL_CGLM_INCLUDE "${NATIVEGUI_CGLM_DIR}")
    elseif(EXISTS "${NATIVEGUI_CGLM_DIR}/include/cglm/cglm.h")
        set(LOGL_CGLM_INCLUDE "${NATIVEGUI_CGLM_DIR}/include")
    else()
        message(FATAL_ERROR "NATIVEGUI_CGLM_DIR=${NATIVEGUI_CGLM_DIR}: no cglm/cglm.h there or in include/")
    endif()
    message(STATUS "learnopengl examples: using cglm from ${LOGL_CGLM_INCLUDE}")
else()
    message(STATUS "learnopengl examples: using the bundled cglm-compatible maths (set NATIVEGUI_CGLM_DIR for cglm)")
endif()

function(logl_example target source)
    add_executable(${target} ${source})
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/common)
    target_link_libraries(${target} PRIVATE nativegui_renderer)
    if(LOGL_CGLM_INCLUDE)
        target_include_directories(${target} PRIVATE ${LOGL_CGLM_INCLUDE})
        target_compile_definitions(${target} PRIVATE LOGL_USE_CGLM)
    endif()
    set_target_properties(${target} PROPERTIES FOLDER "examples/learnopengl")
endfunction()

foreach(name ${LOGL_EXAMPLES})
    logl_example(${name} ${name}.c)
endforeach()

# One source, two starting modes (docs/DIFFERENCES_LowPoly_vs_TrueZ.md).
logl_example(3D_03_textures_lowpoly 3D_03_textures.c)
target_compile_definitions(3D_03_textures_lowpoly PRIVATE LOGL_AFFINE=1)
logl_example(3D_03_textures_truez 3D_03_textures.c)
