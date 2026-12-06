# nui_rhi automated test (nui_rhi_test.c: prints "N checks, M failures"
# and exits non-zero on a failure). Added by the examples build with the
# other examples/<group>/ directories.
#
# The nui_rhi target may be defined after this directory is added, so test
# the option (set on the command line) instead of the target.
if(DEFINED NATIVEGUI_RENDERER AND NOT NATIVEGUI_RENDERER)
    return()
endif()

add_executable(nui_rhi_test nui_rhi_test.c)
target_link_libraries(nui_rhi_test PRIVATE nui_rhi)
add_test(NAME nui_rhi_test COMMAND nui_rhi_test)
