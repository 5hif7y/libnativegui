# LibGW ports of small X11 programs (see README.md). Built with
# -DNATIVEGUI_BUILD_EXAMPLES=ON. tabbed_gw is Win32 only (a stub on X11).
add_executable(dmenu_gw dmenu/dmenu_gw.c)
add_executable(st_gw st/st_gw.c)
add_executable(tabbed_gw tabbed/tabbed_gw.c)
add_executable(notepad_gw notepad/notepad.c)
foreach(port dmenu_gw st_gw tabbed_gw notepad_gw)
    target_link_libraries(${port} PRIVATE nativegui)
    if(MSVC)
        # Spanish UI strings in wide literals: read the sources as UTF-8.
        target_compile_options(${port} PRIVATE /utf-8)
    endif()
endforeach()
