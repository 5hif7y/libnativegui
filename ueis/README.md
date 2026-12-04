# libnativeueis
**Native user-input event system (GUI and terminal)**

`libnativeueis` is a lightweight, non-blocking event queue for programs that
read the keyboard and the mouse, from a window or from a terminal, without
heavy dependencies like `ncurses`. Events are 32-byte `NG_Event`s, polled or
waited for like in SDL.

It is an optional part of libnativegui (CMake option `NATIVEGUI_BUILD_UEIS`,
target `nativeueis`); libnativegui does not depend on it.

## Features
- Non-blocking polling (`ue_poll_event`), blocking waits with or without a
  timeout (`ue_wait_event`, `ue_wait_event_timeout`).
- Keyboard (key codes = Win32 virtual keys = libnativegui's `GW_KEY_*`,
  modifiers `UE_MOD_*` = `GW_MOD_*`), UTF-8 text, mouse buttons, motion and
  wheel, resize, quit (window close, Ctrl+C).
- Backends:
  - **Win32 GUI** (`UE_SUBSYS_GUI`): the thread's window messages.
  - **Win32 console** (`UE_SUBSYS_TUI`): `ReadConsoleInput` records.
  - **POSIX terminal** (`UE_SUBSYS_TUI`): raw mode, xterm mouse reporting,
    VT/xterm input parsed by `ue_parse_ansi_input` (also usable on its own
    for a pty or socket), `SIGWINCH` for resizes, `SIGINT` as quit.
  - POSIX GUI mode has no OS source (libnativegui's X11 loop reads the
    window system): only events pushed with `ue_push_event`.
- Bridge to libnativegui (`include/ueis_gw.h`, target `nativeueis_gw`):
  `ue_gw_backend` fills a `NuiEventBackend`, so `GW_WaitEvent` returns
  terminal input next to window events (`NUI_EVT_BACKEND_MERGE`) or ueis events
  only (`NUI_EVT_BACKEND_REPLACE`).

## Build Instructions
From libnativegui (default ON):

```sh
cmake -S . -B build && cmake --build build
```

or on its own:

```sh
cmake -S ueis -B build-ueis && cmake --build build-ueis
```

## Usage
Include `ueis.h` in your project and link against `nativeueis`.

```c
#include <ueis.h>

int main() {
    ue_init(UE_SUBSYS_TUI);
    
    NG_Event event;
    while (ue_wait_event(&event)) {
        if (event.type == NG_EVENT_QUIT) break;
        // Handle input events...
    }
    
    ue_quit();
    return 0;
}
```

With libnativegui windows:

```c
#include "ueis_gw.h"

ue_init(UE_SUBSYS_TUI);
UE_GWBridge bridge;
NuiEventBackend backend;
ue_gw_backend(&backend, &bridge, NULL, NUI_EVT_BACKEND_MERGE);
nui_evt_set_backend(&backend);
GW_Event ev;
while (GW_WaitEvent(&ev)) { /* window and terminal events */ }
```

Tests: `tests/ueis_test.c`, CTest `ueis_test` (queue, parser, POSIX backend through a
pipe, Win32 console backend when a console is attached, bridge).

## Origin
Imported from the LNUI-11 copy (`neomutt-y-offlineimap/libnativeueis`,
2026-08-21), which supersedes the LNUI-10 one. The docs in `docs/` describe
the original Windows console design (in Spanish).
