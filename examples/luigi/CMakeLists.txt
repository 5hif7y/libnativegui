# luigi-inspired demos on nui_ui (see README.md). Built with
# -DNATIVEGUI_BUILD_EXAMPLES=ON.
foreach(demo luigi_basic luigi_unit_converter luigi_theme_demo)
    add_executable(${demo} ${demo}.c luigi_common.h)
    target_link_libraries(${demo} PRIVATE nativegui)
endforeach()
