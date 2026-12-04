# Arquitectura: nui_input (antes libnativeueis)

## 1. Desacoplamiento (Separation of Concerns)
La decisión más importante detrás de `nui_input` (antes `libnativeueis`) fue separarla por completo de `nui_tui` (antes `libnativetui`). Muchos frameworks de consola acoplan la captura de teclado con la función que pinta texto. Nosotros preferimos un diseño inspirado en videojuegos (ej: SDL2).
De este modo, `nui_input_wait_event()` actúa como una tubería pura de datos de entrada.

## 2. Abstracción del Sistema Operativo
Al compilar, el código interactúa directamente con `windows.h`. Sin embargo, `nui_input.h` no exporta dependencias ni tipos del sistema operativo. Esto fue diseñado intencionalmente para permitir futuras reescrituras bajo POSIX (macOS, Linux) modificando únicamente el archivo `nui_input_win32.c` sin que el código de la aplicación cliente tenga que enterarse.

## 3. Manejo de Contexto
El sistema expone un `nui_input_init(NUI_INPUT_SUBSYS_TUI)`. Esto fue diseñado para extenderse en un futuro a diferentes modos de captura de teclado (quizás raw modes específicos). La inicialización maneja las banderas de `SetConsoleMode` apagando `ENABLE_ECHO_INPUT` y `ENABLE_LINE_INPUT`, deshabilitando el comportamiento típico de "pausa" del `cmd` de Windows, permitiendo streaming directo a nuestra TUI.
