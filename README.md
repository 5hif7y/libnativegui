# LibGW-Graph

`LibGW-Graph` is a consolidated C library for cross-platform desktop windowing, graphics, and scientific plotting. It is a unified library that brings together two core components:

1. **LibGW**: A lightweight native OS unifier layer. On Windows, it handles standard window registration, message processing, and double-buffered software rasterization blitted to GDI.
2. **libgraph (Wagner)**: A ported low-level scientific plotting library (originally for X11/Linux) designed by Alexander Wagner for 2D/3D charts, density maps, contour plots, and interactive GUI menus.

By mapping standard X11 drawing concepts to LibGW (via `x11_compat.h`), `LibGW-Graph` allows academic and low-level physics simulations to run natively on Windows without changing their core drawing logic.

## Project Structure

* **Core Windowing & Drawing (LibGW)**:
  * `gw.h` / `gw_internal.h`: Core LibGW API declarations.
  * `gw_win32.c`: Win32 windowing, event queues, and DIB backbuffers.
  * `gw_draw.c`: High-performance software rasterization (lines, circles, text, SVGs).
* **Plotting & GUI (Wagner)**:
  * `mygraph.c` / `mygraph.h` / `menu.c` / `menu.h`: Scientific plotting and menus.
  * `analyse.c`, `contour.c`, `draw2dgraph.c`, `draw3dgraph.c`, `view3d.c`: Numerical analysis and 2D/3D projection logic.
  * `x11_compat.h`: Translation layer mapping X11 types (`Display`, `Window`, `GC`) to LibGW.
* **Third-Party Integrations**:
  * `stb_truetype.h` / `stb_image.h`: Public domain font and image loading.
  * `nanosvg.h` / `nanosvgrast.h`: SVG parsing and rendering.
  * `dirent.h`: Toni Ronkko's POSIX compatibility headers for directory scanning under MSVC.

## Building the Library (Windows)

To build the static library `libgwgraph.lib` on Windows:

1. Open a Visual Studio Developer Command Prompt (x64).
2. Navigate to the `libgw-graph` directory.
3. Run `nmake`:

```cmd
nmake
```

This will compile all sources and pack them into `libgwgraph.lib`.

## Linking with a Client Application

To use this library in your own C application:

1. `#include "mygraph.h"` in your C source files.
2. Link your application with `libgwgraph.lib` and the standard Windows system libraries:
   * `user32.lib`
   * `gdi32.lib`
   * `comdlg32.lib`
   * `shell32.lib`

Example compilation command for a program `test.c`:

```cmd
cl test.c libgwgraph.lib user32.lib gdi32.lib comdlg32.lib shell32.lib /I. /EHsc
```
