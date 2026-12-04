# Arquitectura: nui_tui (antes libnativetui)

## 1. Diseño Inmediato sobre Modo Virtual (Immediate Mode vs Retained Mode)
En contraposición a bibliotecas pesadas de GUI basadas en Widgets (Retained Mode), `libnativetui` se diseñó bajo una filosofía similar a los videojuegos (Immediate Mode).
No hay clases ni estado persistente de los botones o ventanas en la librería. En cada ciclo, el código cliente pinta manualmente desde cero qué caracteres y en qué celdas van. Esto facilita arquitecturas funcionales y orientadas a los datos.

## 2. API C Pura y ANSI Escapes
Se eliminó la dependencia de APIs arcaicas de Windows (`WriteConsoleOutput`) a favor del flag moderno `ENABLE_VIRTUAL_TERMINAL_PROCESSING`. Al hacerlo, todo el motor de renderizado genera cadenas estándar ANSI. 
Esta decisión arquitectónica posiciona a la librería para ser multiplataforma casi al instante, dado que Linux/macOS comparten estas mismas directivas ANSI.

## 3. Subproyectos Demos
Se incrustaron `tmux-like` y `yazi-like` directamente en el CMakeLists.txt bajo `examples/` para validar el ecosistema. Proveen *feedback* directo durante el desarrollo asegurando que las abstracciones sirvan para casos de uso reales sin caer en generalizaciones prematuras.
