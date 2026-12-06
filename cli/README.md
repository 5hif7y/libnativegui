# nui_cli
**Terminal and CLI helpers without screen state**

`nui_cli` is the `cli` module of libnativeui: the stateless part of the
former libnativetui, for programs that print to a terminal without a
virtual screen, and the base `nui_tui` (`tui/`) renders with.

- `NuiCliBuffer` (`nui_cli_buf_append`, `_puts`, `_printf`, `_clear`,
  `_free`): growable, NUL-terminated output buffer.
- ANSI sequences appended to a buffer: `nui_cli_ansi_move`, `_reset`,
  `_style` (attributes `NUI_CLI_ATTR_*` + 24-bit `NuiCliColor`s), `_fg`,
  `_bg`; OSC 8 hyperlinks `nui_cli_ansi_link`, `nui_cli_ansi_hyperlink`.
- UTF-8 and widths: `nui_cli_utf8_decode`, `nui_cli_wcwidth` (compact
  table: combining / zero-width, East Asian wide, emoji),
  `nui_cli_str_width`.
- Styled text: `nui_cli_ansi_seq_len` (length of the escape sequence at
  a position), `nui_cli_ansi_str_width` (printed width, sequences left out),
  `nui_cli_ansi_strip`.
- Clipboard through the terminal: `nui_cli_ansi_clipboard` (OSC 52).
- `nui_cli_get_terminal_size` (console window on Win32, `TIOCGWINSZ` on
  POSIX).

It is an optional part of libnativegui (CMake option `NATIVEGUI_BUILD_CLI`,
target `nui_cli`, no dependencies beyond the OS); `tui/` pulls it in when
that option is off. It also builds on its own: `cmake -S cli -B build-cli`.
The names it replaces are listed in `tui/README.md`.

```c
#include <stdio.h>
#include <nui_cli.h>

NuiCliBuffer b = {0};
nui_cli_ansi_style(&b, (NuiCliColor){255, 200, 0}, (NuiCliColor){0, 0, 0}, NUI_CLI_ATTR_BOLD);
nui_cli_buf_puts(&b, "warning:");
nui_cli_ansi_reset(&b);
nui_cli_buf_puts(&b, " see ");
nui_cli_ansi_hyperlink(&b, "https://example.org/docs", "the docs");
nui_cli_buf_puts(&b, "\n");
fwrite(b.data, 1, b.len, stdout);
nui_cli_buf_free(&b);
```

Tests: `tests/nui_cli_test.c`, CTest `nui_cli_test` (UTF-8, widths,
buffers, ANSI and OSC 8 output).
