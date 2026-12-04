# Terminal UI demos on nui_tui + nui_input (interactive; quit with q or
# Esc). Built when nui_tui is (NATIVEGUI_BUILD_TUI).
if(TARGET nui_tui)
    foreach(demo neovim_like tmux_like yazi_like)
        add_executable(tui_${demo} ${demo}.c)
        target_link_libraries(tui_${demo} PRIVATE nui_tui)
        if(WIN32)
            target_compile_definitions(tui_${demo} PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
    endforeach()
endif()
