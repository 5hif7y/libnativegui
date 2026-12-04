# libnativeueis
**Native Windows Console Event System**

`libnativeueis` is a lightweight, non-blocking event system designed specifically for building Terminal User Interfaces (TUIs) on Windows using pure Win32 API. It avoids heavy dependencies like `ncurses` and provides a clean Event Loop architecture.

## Features
- Non-blocking event polling.
- Asynchronous input handling (Keyboard, Window Resize).
- Easy integration with `libnativetui` or any custom rendering loop.

## Build Instructions
This project uses CMake. To build it as a static library:

```powershell
mkdir build
cd build
cmake ..
cmake --build .
```

## Usage
Include `ueis.h` in your project and link against `nativeueis.lib`.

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
