# Terminal UI demos on libnativetui + libnativeueis (interactive; quit with
# q or Esc). Built when libnativetui is (NATIVEGUI_BUILD_TUI).
if(TARGET nativetui)
    foreach(demo neovim_like tmux_like yazi_like)
        add_executable(tui_${demo} ${demo}.c)
        target_link_libraries(tui_${demo} PRIVATE nativetui)
        if(WIN32)
            target_compile_definitions(tui_${demo} PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
    endforeach()
endif()
