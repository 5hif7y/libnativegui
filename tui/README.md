# libnativetui
**ANSI TUI rendering for Windows and POSIX terminals**

`libnativetui` is a C library for building fast Terminal User Interfaces. It
avoids rendering bottlenecks with double buffering and diff rendering: only
the cells that changed since the last frame are sent, as standard VT/ANSI
sequences (on Windows through `ENABLE_VIRTUAL_TERMINAL_PROCESSING`).

It is an optional part of libnativegui (CMake option `NATIVEGUI_BUILD_TUI`,
target `nativetui`). Input comes from the input module `nui_input` (`input/`), which
`nativetui.h` includes.

## Features
- Virtual screen of cells (UTF-8 character, 24-bit colours, style bits),
  `nt_draw_cell` / `nt_draw_string` / `nt_clear`, `nt_render` diffs and
  writes the whole frame at once (synchronized update).
- Character widths (`nt_wcwidth`, `nt_str_width`): double-width characters
  (CJK, emoji) take two cells, combining marks none.
- Hyperlinks (OSC 8): `nt_draw_link`.
- CLI helpers without a virtual screen: `NT_Buffer` plus `nt_ansi_move`,
  `nt_ansi_style`, `nt_ansi_hyperlink`...; `nt_get_terminal_size`.
- Output sink (`nt_set_output`): frames can go anywhere, e.g. a buffer in
  tests or a socket.

## Demos
`examples/tui/`: `neovim_like` (modal editor), `tmux_like` (panes),
`yazi_like` (file list). Built with the examples (`tui_neovim_like`...).

## Build Instructions
From libnativegui (default ON, together with `input/`):

```sh
cmake -S . -B build && cmake --build build
```

or on its own (pulls in `../input`):

```sh
cmake -S tui -B build-tui && cmake --build build-tui
```

## Usage
Include `nativetui.h` and link against `nativetui`.

```c
#include <nativetui.h>

int main() {
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    nt_init();
    int w = 80, h = 24;
    nt_get_terminal_size(&w, &h);
    NT_VirtualScreen* vs = nt_screen_create(w, h);
    
    // Draw directly to virtual screen
    NT_Color fg = {255, 255, 255};
    NT_Color bg = {0, 0, 0};
    nt_draw_string(vs, 10, 5, "Hello World!", fg, bg, NT_STYLE_BOLD);
    
    // Push buffer to screen efficiently
    nt_render(vs);
    
    NuiInputEvent ev;
    while (nui_input_wait_event(&ev) && ev.type != NUI_INPUT_EVENT_QUIT && ev.type != NUI_INPUT_EVENT_KEY_DOWN) {}
    
    nt_screen_destroy(vs);
    nt_quit();
    nui_input_quit();
    return 0;
}
```

Tests: `examples/gw_tui_test.c` (headless: grid, widths, ANSI output).

## Origin
Imported from `LNUI-11-MDHTML-engine/neomutt-y-offlineimap/libnativetui`
(2026-08-21), the newest copy; this README and `docs/` come from the older
`OBSOLETE/libnativetui_A_publicar`, which had them. The docs describe the
original design (in Spanish).
