# libnativetui
**High-Performance ANSI TUI Rendering for Windows**

`libnativetui` is a C library for building ultra-fast Terminal User Interfaces. It avoids rendering bottlenecks by employing Double Buffering and Diff-Rendering directly in the Windows console via modern Virtual Terminal Sequences.

## Included Demos
This repository includes two high-performance subprojects as examples:
- `tmux-like`: A multiplexer pane rendering engine.
- `yazi-like`: A file explorer UI prototype.

## Build Instructions
This project requires `libnativeueis`. Configure it as an `extern/` submodule.

```powershell
mkdir build
cd build
cmake ..
cmake --build .
```

## Usage
Include `nativetui.h` and link against `nativetui.lib`.

```c
#include <nativetui.h>

int main() {
    nt_init();
    NT_VirtualScreen* vs = nt_screen_create(80, 24);
    
    // Draw directly to virtual screen
    NT_Color fg = {255, 255, 255};
    NT_Color bg = {0, 0, 0};
    nt_draw_cell(vs, 10, 5, "Hello World!", fg, bg, NT_STYLE_BOLD);
    
    // Push buffer to screen efficiently
    nt_render(vs);
    
    nt_screen_destroy(vs);
    nt_quit();
    return 0;
}
```
