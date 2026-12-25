# nui_input (formerly libnativeueis)
**Native user-input event system (GUI and terminal)**

`nui_input` is the `input` module of libnativeui: a lightweight, non-blocking
event queue for programs that read the keyboard and the mouse, from a window
or from a terminal, without heavy dependencies like `ncurses`. Events are
32-byte `NuiInputEvent`s, polled or waited for like in SDL.

It is an optional part of libnativegui (CMake option `NATIVEGUI_BUILD_INPUT`,
target `nui_input`); libnativegui does not depend on it.

This module was imported as **libnativeueis** (`ueis/`, `ueis.h`, `ue_*`,
`UE_*`, `NG_Event`, target `nativeueis`) and renamed to the `nui_` scheme:

| Before | Now |
|---|---|
| `ueis/`, `ueis.h`, `ueis_gw.h` | `input/`, `nui_input.h`, `nui_input_evt.h` |
| `ue_*` (`ue_init`, `ue_wait_event`...) | `nui_input_*` (`nui_input_init`, `nui_input_wait_event`...) |
| `ue_parse_ansi_input` | `nui_input_parse_ansi` |
| `NG_Event`, `NG_EventType`, `NG_EVENT_*` | `NuiInputEvent`, `NuiInputEventType`, `NUI_INPUT_EVENT_*` |
| `UE_Subsystem`, `UE_SUBSYS_*`, `UE_KEY_*`, `UE_MOD_*` | `NuiInputSubsystem`, `NUI_INPUT_SUBSYS_*`, `NUI_INPUT_KEY_*`, `NUI_INPUT_MOD_*` |
| `UE_GWBridge`, `ue_gw_translate`, `ue_gw_backend` | `NuiInputEvtBridge`, `nui_input_evt_translate`, `nui_input_evt_backend` |
| targets `nativeueis`, `nativeueis_gw` | `nui_input`, `nui_input_evt_backend` |
| option `NATIVEGUI_BUILD_UEIS` | `NATIVEGUI_BUILD_INPUT` (`NATIVEGUI_BUILD_UEIS=OFF` still turns it off, with a deprecation warning) |

## Features
- Non-blocking polling (`nui_input_poll_event`), blocking waits with or
  without a timeout (`nui_input_wait_event`, `nui_input_wait_event_timeout`).
- Keyboard (key codes = Win32 virtual keys = libnativegui's `NUI_EVT_KEY_*`,
  modifiers `NUI_INPUT_MOD_*` = `NUI_EVT_MOD_*`), UTF-8 text, mouse buttons,
  motion and wheel, resize, quit (window close, Ctrl+C). In a terminal the
  mouse can be turned off (`nui_input_set_mouse(0)`) so the terminal keeps
  its own text selection.
- Backends:
  - **Win32 GUI** (`NUI_INPUT_SUBSYS_GUI`): the thread's window messages.
  - **Win32 console** (`NUI_INPUT_SUBSYS_TUI`): `ReadConsoleInput` records.
  - **POSIX terminal** (`NUI_INPUT_SUBSYS_TUI`): raw mode, xterm mouse
    reporting, VT/xterm input parsed by `nui_input_parse_ansi` (also usable
    on its own for a pty or socket), `SIGWINCH` for resizes, `SIGINT` as
    quit. `SIGTERM`, `SIGHUP` and `SIGQUIT` put the terminal mode back and
    turn mouse reporting off, then go on to the previous handler or the
    default action (nui_tui does the same for the alternate screen).
  - POSIX GUI mode has no OS source (libnativegui's X11 loop reads the
    window system): only events pushed with `nui_input_push_event`.
- Bridge to the event loop (`include/nui_input_evt.h`, target
  `nui_input_evt_backend`): `nui_input_evt_backend` fills a
  `NuiEventBackend`, so `nui_evt_wait` returns terminal input next to window
  events (`NUI_EVT_BACKEND_MERGE`) or input events only
  (`NUI_EVT_BACKEND_REPLACE`).

## Build Instructions
From libnativegui (default ON):

```sh
cmake -S . -B build && cmake --build build
```

or on its own:

```sh
cmake -S input -B build-input && cmake --build build-input
```

## Usage
Include `nui_input.h` in your project and link against `nui_input`.

```c
#include <nui_input.h>

int main() {
    nui_input_init(NUI_INPUT_SUBSYS_TUI);
    
    NuiInputEvent event;
    while (nui_input_wait_event(&event)) {
        if (event.type == NUI_INPUT_EVENT_QUIT) break;
        // Handle input events...
    }
    
    nui_input_quit();
    return 0;
}
```

With libnativegui windows (link `nui_input_evt_backend`):

```c
#include "nui_input_evt.h"

nui_input_init(NUI_INPUT_SUBSYS_TUI);
NuiInputEvtBridge bridge;
NuiEventBackend backend;
nui_input_evt_backend(&backend, &bridge, NULL, NUI_EVT_BACKEND_MERGE);
nui_evt_set_backend(&backend);
NuiEvent ev;
while (nui_evt_wait(&ev)) { /* window and terminal events */ }
```

Tests: `tests/nui_input_test.c`, CTest `nui_input_test` (queue, parser,
POSIX backend through a pipe, Win32 console backend when a console is
attached, bridge).

## Origin
Imported as libnativeueis from the LNUI-11 copy
(`neomutt-y-offlineimap/libnativeueis`, 2026-08-21), which supersedes the
LNUI-10 one. The docs in `docs/` describe the original Windows console
design (in Spanish), with the identifiers updated to the current names.
