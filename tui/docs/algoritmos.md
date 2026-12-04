# Análisis Algorítmico: nui_tui (antes libnativetui)

## 1. Diff-Rendering (Doble Búfer Analítico)
El cuello de botella tradicional de las interfaces de texto es enviar demasiados comandos de pintado por stdout, lo que produce parpadeo (flickering). El algoritmo principal en `nui_tui_render` resuelve esto comparando el *Front Buffer* (lo que está en la pantalla real) con el *Back Buffer* (la matriz virtual `NuiTuiScreen`).

Solo se envían secuencias de escape ANSI para las celdas que sufrieron modificaciones hash/memcmp reales.

## 2. Rasterización de Pincel (nui_tui_draw_cell)
`nui_tui_draw_cell` actúa como el algoritmo de "pintado de píxeles", pero en una grilla discreta de texto. Al aceptar parámetros de foreground, background y style, el algoritmo empaqueta estos datos y los superpone de manera segura sin desbordar los límites del buffer (clipping manual 2D).

## 3. Cursor Move Optimization
Para evitar emitir secuencias de salto de cursor innecesarias (`\x1b[y;xH`), el algoritmo iterativo de `nui_tui_render` rastrea el último eje Y pintado y si el siguiente cambio está contiguo en X, simplemente continúa el flujo del stdout concatenando caracteres.
