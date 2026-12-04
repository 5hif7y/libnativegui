# Arquitectura: libnativeueis

## 1. Desacoplamiento (Separation of Concerns)
La decisión más importante detrás de `libnativeueis` fue separarla por completo de `libnativetui`. Muchos frameworks de consola acoplan la captura de teclado con la función que pinta texto. Nosotros preferimos un diseño inspirado en videojuegos (ej: SDL2).
De este modo, `ue_wait_event()` actúa como una tubería pura de datos de entrada.

## 2. Abstracción del Sistema Operativo
Al compilar, el código interactúa directamente con `windows.h`. Sin embargo, `ueis.h` no exporta dependencias ni tipos del sistema operativo. Esto fue diseñado intencionalmente para permitir futuras reescrituras bajo POSIX (macOS, Linux) modificando únicamente el archivo `ueis_win.c` sin que el código de la aplicación cliente tenga que enterarse.

## 3. Manejo de Contexto
El sistema expone un `ue_init(UE_SUBSYS_TUI)`. Esto fue diseñado para extenderse en un futuro a diferentes modos de captura de teclado (quizás raw modes específicos). La inicialización maneja las banderas de `SetConsoleMode` apagando `ENABLE_ECHO_INPUT` y `ENABLE_LINE_INPUT`, deshabilitando el comportamiento típico de "pausa" del `cmd` de Windows, permitiendo streaming directo a nuestra TUI.
