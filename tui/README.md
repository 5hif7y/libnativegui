# nui_tui (formerly libnativetui)
**ANSI TUI rendering for Windows and POSIX terminals**

`nui_tui` is the `tui` module of libnativeui, a C library for building fast
Terminal User Interfaces. It avoids rendering bottlenecks with double
buffering and diff rendering: only the cells that changed since the last
frame are sent, as standard VT/ANSI sequences (on Windows through
`ENABLE_VIRTUAL_TERMINAL_PROCESSING`).

It is an optional part of libnativegui (CMake option `NATIVEGUI_BUILD_TUI`,
target `nui_tui`). It is built on the `cli` module `nui_cli` (`cli/`:
output buffer, ANSI sequences, character widths, terminal size), and input
comes from the input module `nui_input` (`input/`); `nui_tui.h` includes
both headers.

This module was imported as **libnativetui** (`nativetui.h`, `nt_*`, `NT_*`,
target `nativetui`) and renamed to the `nui_` scheme. Its stateless helpers
went to `nui_cli`:

| Before | Now |
|---|---|
| `nativetui.h`, target `nativetui` | `nui_tui.h`, target `nui_tui` |
| `NT_VirtualScreen`, `NT_Cell`, `NT_Color` | `NuiTuiScreen`, `NuiTuiCell`, `NuiTuiColor` (= `NuiCliColor`) |
| `NT_STYLE_*`, cell field `style` | `NUI_TUI_ATTR_*` (= `NUI_CLI_ATTR_*`), cell field `attr` |
| `nt_init`, `nt_quit`, `nt_screen_*`, `nt_draw_*`, `nt_clear`, `nt_render`, `nt_force_redraw` | `nui_tui_init`, `nui_tui_quit`, `nui_tui_screen_*`, `nui_tui_draw_*`, `nui_tui_clear`, `nui_tui_render`, `nui_tui_force_redraw` |
| `NT_OutputFn`, `nt_set_output` | `NuiTuiOutputFn`, `nui_tui_set_output` |
| `NT_Buffer`, `nt_buf_*` | `NuiCliBuffer`, `nui_cli_buf_*` (`nui_cli.h`) |
| `nt_ansi_*` (move, reset, style, fg, bg, link, hyperlink) | `nui_cli_ansi_*` |
| `nt_utf8_decode`, `nt_wcwidth`, `nt_str_width` | `nui_cli_utf8_decode`, `nui_cli_wcwidth`, `nui_cli_str_width` |
| `nt_get_terminal_size` | `nui_cli_get_terminal_size` |

## Features
- Virtual screen of cells (UTF-8 character, 24-bit colours, attribute
  bits), `nui_tui_draw_cell` / `nui_tui_draw_string` / `nui_tui_clear`;
  `nui_tui_render` diffs and writes the whole frame at once (synchronized
  update).
- Character widths (`nui_cli_wcwidth`, `nui_cli_str_width`): double-width
  characters (CJK, emoji) take two cells, combining marks none.
- Hyperlinks (OSC 8): `nui_tui_draw_link`.
- Styled strings (`nui_tui_draw_ansi`): text with SGR colours / attributes
  and OSC 8 links, as lipgloss / glamour-style libraries build their views,
  drawn into a box of cells, so string-based UIs get the diff renderer.
- Terminal default colours: `NUI_TUI_ATTR_DEFAULT_FG` / `_BG` (sent as
  SGR 39 / 49) and `nui_tui_clear_default`, to keep the user's background.
- Output sink (`nui_tui_set_output`): frames can go anywhere, e.g. a buffer
  in tests or a socket.
- CLI output without a virtual screen: see `nui_cli` (`cli/README.md`).

## Demos
`examples/tui/`: `neovim_like` (modal editor), `tmux_like` (panes),
`yazi_like` (file list). Built with the examples (`tui_neovim_like`...).

## Build Instructions
From libnativegui (default ON, together with `cli/` and `input/`):

```sh
cmake -S . -B build && cmake --build build
```

or on its own (pulls in `../cli` and `../input`):

```sh
cmake -S tui -B build-tui && cmake --build build-tui
```

## Usage
Include `nui_tui.h` and link against `nui_tui`.

```c
#include <nui_tui.h>

int main() {
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    nui_tui_init();
    int w = 80, h = 24;
    nui_cli_get_terminal_size(&w, &h);
    NuiTuiScreen* vs = nui_tui_screen_create(w, h);
    
    // Draw directly to virtual screen
    NuiTuiColor fg = {255, 255, 255};
    NuiTuiColor bg = {0, 0, 0};
    nui_tui_draw_string(vs, 10, 5, "Hello World!", fg, bg, NUI_TUI_ATTR_BOLD);
    
    // Push buffer to screen efficiently
    nui_tui_render(vs);
    
    NuiInputEvent ev;
    while (nui_input_wait_event(&ev) && ev.type != NUI_INPUT_EVENT_QUIT && ev.type != NUI_INPUT_EVENT_KEY_DOWN) {}
    
    nui_tui_screen_destroy(vs);
    nui_tui_quit();
    nui_input_quit();
    return 0;
}
```

Tests: `tests/nui_tui_test.c`, CTest `nui_tui_test` (headless: grid, wide
cells, renderer output); the widths and ANSI helpers are tested in
`cli/tests/nui_cli_test.c`.

## Origin
Imported as libnativetui from
`LNUI-11-MDHTML-engine/neomutt-y-offlineimap/libnativetui` (2026-08-21),
the newest copy; this README and `docs/` come from the older
`OBSOLETE/libnativetui_A_publicar`, which had them. The docs describe the
original design (in Spanish), with the identifiers updated to the current
names.
