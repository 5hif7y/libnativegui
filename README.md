# libnativegui

`libnativegui` is a consolidated C library for cross-platform desktop windowing, graphics, and scientific plotting. It is a unified library that brings together two core components:

1. **LibGW**: A lightweight native OS unifier layer. On Windows, it handles standard window registration, message processing, and double-buffered software rasterization blitted to GDI.
2. **libgraph (Wagner)**: A ported low-level scientific plotting library (originally for X11/Linux) designed by Alexander Wagner for 2D/3D charts, density maps, contour plots, and interactive GUI menus.

By mapping standard X11 drawing concepts to LibGW (via `x11_compat.h`), `libnativegui` allows academic and low-level physics simulations to run natively on Windows without changing their core drawing logic.

## Project Structure

* **Core Windowing & Drawing (LibGW)**:
  * `gw.h` / `gw_internal.h`: Core LibGW API declarations.
  * `gw_win32.c` / `gw_x11.c`: Win32 (Windows) and X11 (Unix-like) windowing and event queues.
  * `gw_draw.c`: High-performance software rasterization (lines, circles, text, SVGs).
  * `nui_evt_backend.c` / `nui_evt_backend.h`: Pluggable event backend (`nui_evt_set_backend`, `NuiEventBackend`; included by `gw.h`): an external source (the `input` module, a test injector...) can feed or replace the native event queue.
* **Optional input and terminal libraries**:
  * `input/`: the input module `nui_input` (formerly libnativeueis, `ueis/`), keyboard/mouse events from windows or terminals (Win32 GUI and console, POSIX terminal), with a bridge to `nui_evt_set_backend` (`nui_input_evt_backend`). CMake option `NATIVEGUI_BUILD_INPUT` (ON); see `input/README.md`.
  * `cli/`: the cli module `nui_cli` (split out of libnativetui), stateless terminal / CLI helpers: output buffer, ANSI and OSC 8 sequences, character widths, terminal size. CMake option `NATIVEGUI_BUILD_CLI` (ON); see `cli/README.md`.
  * `tui/`: the tui module `nui_tui` (formerly libnativetui), double-buffered ANSI terminal UI (cell grid, wide characters, hyperlinks) on `nui_cli` and the input module (`nui_input`); demos in `examples/tui/`. CMake option `NATIVEGUI_BUILD_TUI` (ON); see `tui/README.md`.
* **Plotting & GUI (Wagner)**:
  * `mygraph.c` / `mygraph.h` / `menu.c` / `menu.h`: Scientific plotting and menus.
  * `analyse.c`, `contour.c`, `draw2dgraph.c`, `draw3dgraph.c`, `view3d.c`: Numerical analysis and 2D/3D projection logic.
  * `x11_compat.h`: Translation layer mapping X11 types (`Display`, `Window`, `GC`) to LibGW.
* **Third-Party Integrations**:
  * `stb_truetype.h` / `stb_image.h`: Public domain font and image loading.
  * FreeType + HarfBuzz (optional, not bundled): see [Text rendering with FreeType](#text-rendering-with-freetype-optional).
  * `nanosvg.h` / `nanosvgrast.h`: SVG parsing and rendering.
  * `dirent.h`: Toni Ronkko's POSIX compatibility headers for directory scanning under MSVC.

## Building the Library (CMake)

This library supports building with **CMake** on both Windows (MSVC, MinGW, Clang) and UNIX-like systems (Linux, macOS, BSD).

### Building on Windows/Unix:

1. Create a build directory:
   ```bash
   mkdir build
   cd build
   ```
2. Run CMake configuration:
   ```bash
   cmake ..
   ```
3. Build the library:
   ```bash
   cmake --build .
   ```

On Windows, this generates `libnativegui.lib` (or `libnativegui.a` for MinGW). On Unix-like systems, this searches for the native X11 development headers and builds `libnativegui.a`.

### Alternative Building on Windows (MSVC NMake)

You can also compile directly using MSVC NMake:
1. Open a Visual Studio Developer Command Prompt.
2. Run:
   ```cmd
   nmake
   ```
   This generates the static library `libnativegui.lib`.

### Text rendering with FreeType (optional)

By default text is rasterized with the bundled `stb_truetype.h`: no dependencies, builds anywhere. The CMake option `NATIVEGUI_FREETYPE=ON` (OFF by default) puts **FreeType**, and **HarfBuzz** when it is found, behind the same functions: `GW_LoadFont`, `GW_LoadFontFromMemory`, `GW_DrawText` / `GW_DrawTextUTF8`, `GW_MeasureText` / `GW_MeasureTextUTF8` and `GW_GetFontMetrics`. Callers change nothing. The API, the UTF-8 and wide input, the meaning of the size (ascent − descent in pixels), the baseline at `y + ascent`, tabs as 4 spaces and the clip rect all stay the same. It was first written for a terminal emulator, for sharper glyphs at small sizes and for programming ligatures.

What each backend does:

| | stb_truetype (default) | FreeType | FreeType + HarfBuzz |
|---|---|---|---|
| Hinting | none | light hinting: stems, x-height and baseline on the pixel grid | same |
| Shaping | one glyph per codepoint, kerning from `kern`/GPOS pairs | one glyph per codepoint, `kern` table kerning | ligatures and contextual alternates (`=>`, `!=` in Fira Code or Cascadia Code), GPOS kerning, combining marks, complex scripts |
| Advances | each one rounded down to a whole pixel | added up in 1/64 pixel | same |
| Fonts | TrueType, OpenType (CFF) | also font collections (first face), bitmap-only fonts (`.fon`, `.bdf`, `.pcf`, nearest size) and embedded bitmaps | same |

Neither backend does:

- **Font fallback.** Glyphs missing from the font draw as its `.notdef` box.
- **Color emoji.**
- **Bidirectional reordering.** A right-to-left run is shaped, but a mixed line is not reordered.
- **LCD subpixel rendering.**

If FreeType cannot open a font, that font uses stb_truetype. Widths and metrics are close between backends but not identical, because of hinting and rounding. `examples/gw_text_test.c` checks how close they are.

Enabling it:

```bash
# Linux: FreeType and HarfBuzz development packages (e.g. libfreetype-dev libharfbuzz-dev)
cmake -S . -B build -DNATIVEGUI_FREETYPE=ON
cmake --build build
```

```cmd
:: Windows with vcpkg (vcpkg install freetype harfbuzz --triplet x64-windows)
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DNATIVEGUI_FREETYPE=ON -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

`NATIVEGUI_HARFBUZZ` decides the shaping:

- `AUTO` (default): uses HarfBuzz if found, as the `harfbuzz::harfbuzz` CMake package or as `hb.h` plus the library.
- `ON`: requires HarfBuzz.
- `OFF`: uses FreeType alone.

CMake projects linking the `nativegui` target get FreeType and HarfBuzz with it. Other builds must add them by hand:

- **Linux:** `-lfreetype -lharfbuzz`.
- **Windows:** `freetype.lib harfbuzz.lib`. With vcpkg's dynamic triplet, their DLLs also go next to the executable.

The NMake Makefile builds the stb_truetype version only. A build that compiles `src/*.c` itself turns the backend on with `-DGW_USE_FREETYPE` (plus `-DGW_USE_HARFBUZZ`). It also accepts the older `-DUSE_FREETYPE`, which means both.

### Optional module: nui_rhi (render hardware interface)

`include/nui_rhi.h` and `include/nui_rhi2d.h` (formerly `IRenderer.h`) are a
rendering API on top of LibGW, built as a separate library (CMake target
`nui_rhi`, option `NATIVEGUI_RENDERER`, ON by default); the core `nativegui`
library does not depend on it.

* **Explicit API** (`nui_rhi.h`, `nui_rhi_*`): a device (`NuiRhiDevice`,
  from `nui_rhi_create_device` or `nui_rhi_create_offscreen_device`);
  buffers, textures and pipelines are created up front; drawing is recorded
  into command buffers (`nui_rhi_cmd_*`) and executed by `nui_rhi_submit`,
  then `nui_rhi_present`.
* **2D layer** (`nui_rhi2d.h`, `nui_rhi2d_*`): `nui_rhi2d_begin_frame`,
  `nui_rhi2d_fill_rect`, `nui_rhi2d_fill_polygon`, `nui_rhi2d_draw_text`...
  `nui_rhi2d_end_frame`, implemented on top of the explicit API (one code
  path for every backend).
* **Backends**: software (always; window or offscreen target) and OpenGL 1.x
  fixed function (`-DNATIVEGUI_RENDERER_GL1=ON`, Win32 only for now). There
  is no Vulkan backend.

The NMake Makefile builds only the core library. Test:
`examples/renderer/gw_renderer_test.c`, an example group built with the other
examples (`ctest`, or run `gw_renderer_test`). Examples: `examples/learnopengl/`
(learnopengl-style tutorials on both API levels).

## Linking with a Client Application

To use this library in your own C application:

1. `#include "mygraph.h"` in your C source files.
2. Link your application with the compiled static library and the required platform libraries:
   * **Windows**: `user32.lib`, `gdi32.lib`, `comdlg32.lib`, `shell32.lib`.
   * **Unix**: `-lX11`, `-lm`.

Example compilation command on Windows (MSVC):
```cmd
cl test.c libnativegui.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /I. /EHsc
```
