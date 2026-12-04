# IRenderer automated test (gw_renderer_test.c: prints "N checks, M failures"
# and exits non-zero on a failure). Added by the examples build with the
# other examples/<group>/ directories.
#
# nativegui_renderer may be defined after this directory is added, so test
# the option (set on the command line) instead of the target.
if(DEFINED NATIVEGUI_RENDERER AND NOT NATIVEGUI_RENDERER)
    return()
endif()

add_executable(gw_renderer_test gw_renderer_test.c)
target_link_libraries(gw_renderer_test PRIVATE nativegui_renderer)
add_test(NAME gw_renderer_test COMMAND gw_renderer_test)
