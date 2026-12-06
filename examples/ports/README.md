# libnativegui ports of small X11 programs

Ports written while LibGW was being designed (the GUI-WIN32X11 work). Each one runs a classic X11 tool, or a clone of one, on `nui.h`.

| Program | Folder | After | Win32 | X11 | License |
|---|---|---|---|---|---|
| `dmenu_nui` | `dmenu/` | [suckless dmenu](https://tools.suckless.org/dmenu/) 5.2 | yes | yes | MIT/X: derived from `dmenu.c`; [`dmenu/LICENSE`](dmenu/LICENSE) |
| `st_nui` | `st/` | [suckless st](https://st.suckless.org/) | yes | yes | Repository MIT: own code with no st source; st's [`LICENSE`](st/LICENSE) kept for attribution |
| `tabbed_nui` | `tabbed/` | [suckless tabbed](https://tools.suckless.org/tabbed/) | yes | stub | Repository MIT: own Win32 code; tabbed's [`LICENSE`](tabbed/LICENSE) kept for attribution |
| `notepad_nui` | `notepad/` | Windows Notepad | yes | yes | Repository MIT (own code) |

Only the `*_gw.c` files are here. None of them needs the upstream sources (`drw.c`, `util.c`, `st.c`, `x.c`, `tabbed.c`), so no upstream tree is included.

## The programs

- **`dmenu_nui`** reads lines from stdin, filters them as you type and prints the chosen one. It takes dmenu's options `-b -i -l -p -fn -fs -nb -nf -sb -sf -v`, plus `-c` for a box centred on the screen, half the screen wide. `-fn` takes a `.ttf` path.
  - Win32: a borderless topmost popup that closes when it loses the foreground.
  - X11: an override-redirect window that grabs the keyboard, as dmenu does.

  Examples: `dir /b | dmenu_nui -l 10` or `ls | dmenu_nui -c -l 10`.
- **`st_nui`** is a 100×30 terminal with an ANSI subset: cursor moves, erase, 8 colors. The shell is `$NUI_SHELL` (or the old `$GW_SHELL`), else `%COMSPEC%` or `$SHELL`. It runs through `nui_wsi_spawn_process`:
  - Win32: pipes, not a ConPTY, so full-screen console programs do not work;
  - X11: `forkpty`.
- **`tabbed_nui`** starts two `notepad.exe` and one `cmd.exe` and embeds their windows as tabs with `SetParent`. Click a tab to switch, or its "x" to close it.
  - On X11 it builds as a stub that only says it is Win32-only. Embedding there is XEmbed, which suckless tabbed itself already does.
  - On Windows 11, Notepad is a packaged app whose window does not belong to the process it starts, so it may not be found.
- **`notepad_nui`** is a small editor for UTF-8 files. It has an "Archivo" menu (Spanish UI) and Ctrl+N/O/S. It uses the native dialogs on Win32 and the built-in libnativegui ones on X11.

Fonts come from `port_font.h`: the path given (`-fn` in dmenu), else `$NUI_FONT` (or the old `$GW_FONT`), else a system font (Consolas or Segoe UI; DejaVu, Noto or Liberation), else `nui_gfx_load_font`'s own fallback list.

## Building

```sh
cmake -S . -B build -DNATIVEGUI_BUILD_EXAMPLES=ON
cmake --build build
```

## Changes from the archived versions

The files were first committed verbatim. The changes to build them on today's libnativegui are in the commit after that:

- **All:**
  - include paths: `nui_internal.h` now lives in `include/`;
  - fonts through `port_font.h`;
  - `/utf-8` on MSVC, because the Spanish strings are in wide literals.
- **`dmenu_nui`:**
  - X11: screen size, override-redirect placement and the keyboard grab;
  - redraws on expose and resize;
  - `strncasecmp` in place of `_strnicmp` on POSIX;
  - the CRT function pointers are set at run time, because with `/MD` they are not constant initializers.
- **`st_nui`:** the error message uses `%ls`, since `%hs` is MSVC-only.
- **`notepad_nui`:**
  - `nui_wsi_utf8_to_wide` and `nui_wsi_wide_to_utf8` no longer accept a `NULL` buffer to query a size. With that, opening a file gave empty lines and saving wrote nothing; it now sizes the buffers itself.
  - Paging and clicks use the real window height instead of a fixed 600.
  - Dialog results are freed with `nui_wsi_free`.
- **`tabbed_nui`:** an X11 stub.

## Not included: sxiv

There is also a port of [sxiv](https://github.com/xyb3rt/sxiv), the image viewer (`image_gw.c`, `main_gw.c`, `thumbs_gw.c`, `window_gw.c`). sxiv is **GPL-2.0**, and its port is a derived work, so it cannot go into this MIT repository. It stays in the archived GUI-WIN32X11 workdir. To publish it, it needs its own GPL-2.0 repository.
