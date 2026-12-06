# libnativegui ports of small X11 programs (see README.md). Built with
# -DNATIVEGUI_BUILD_EXAMPLES=ON. tabbed_nui is Win32 only (a stub on X11).
add_executable(dmenu_nui dmenu/dmenu_nui.c)
add_executable(st_nui st/st_nui.c)
add_executable(tabbed_nui tabbed/tabbed_nui.c)
add_executable(notepad_nui notepad/notepad.c)
foreach(port dmenu_nui st_nui tabbed_nui notepad_nui)
    target_link_libraries(${port} PRIVATE nativegui)
    if(MSVC)
        # Spanish UI strings in wide literals: read the sources as UTF-8.
        target_compile_options(${port} PRIVATE /utf-8)
    endif()
endforeach()
