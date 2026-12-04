# Retroalimentación (Backports) hacia `libnativegui`

Tras haber desarrollado tanto **Native Excalidraw** como **Native Terminal** utilizando la misma librería gráfica fundacional `libnativegui`, hemos descubierto varias carencias en la librería base que tuvimos que suplir "parcheando" los proyectos a nivel local.

A continuación, se detalla la propuesta formal de todas las características y algoritmos que deberíamos **extraer de estos proyectos e integrar nativamente dentro de `libnativegui`** para madurar la librería gráfica y que futuros proyectos se beneficien de ellas desde el día cero.

## 1. Parches Locales que Deben Formalizarse
Durante el desarrollo, nos dimos cuenta de que la librería carecía de ciertas abstracciones del Sistema Operativo que tuvimos que esquivar manualmente en `main.c`:

* **Manejo del Teclado y Modificadores (Key States):** En Excalidraw tuvimos que usar `GetKeyState(VK_CONTROL)` (API de Windows pura) en el `main.c` para detectar `Ctrl+Z` y `Ctrl+Y`. `libnativegui` debería abstraer esto añadiendo los campos `bool ctrl`, `bool shift`, y `bool alt` nativamente dentro de la estructura general de eventos (`NuiEvent`) para que sea multiplataforma.
* **Fallbacks de Fuentes Tipográficas:** Si `nui_gfx_load_font` falla porque la fuente no existe en el sistema (por ejemplo, buscar "Segoe UI" en Linux o macOS), el programa colapsa o no dibuja texto. `libnativegui` debería tener un mecanismo de cascada nativo para intentar cargar fuentes predeterminadas ("sans-serif", "monospace") de manera segura.

## 2. Abstracciones a Extraer de `native-excalidraw`
Excalidraw empujó los límites estéticos y matemáticos del rasterizador por software. Las siguientes piezas arquitectónicas son demasiado valiosas para quedarse solo en este proyecto:

* **Motor de Geometría SDF Branchless (`sdRoundRect`):** El flamante algoritmo de *Signed Distance Fields* que implementamos para dibujar botones redondeados y sombras suaves sin condicionales de cuadrante. Debería exponerse como primitivas en la librería: `GW_DrawRoundedRect` y `GW_DrawBoxShadow`.
* **Motor de Composición (Alpha Blending):** `libnativegui` originalmente solo pintaba píxeles opacos. Nuestra función rápida de mezcla analítica `UI_BlendPixel` (usando la Ecuación Porter-Duff Source-Over) debe trasladarse al núcleo de la librería. Esto permitirá a todos los proyectos futuros soportar canal alfa (transparencia) sin depender de APIs de hardware.
* **Widgets Estándar de Interfaz (Sliders y Toggles):** Las matemáticas de interacción que escribimos en `ui_toolbar.c` para arrastrar la barra de Opacidad y el botón de *Toggle* (Presión Variable) deberían generalizarse en funciones retenidas/inmediatas (ej: `GW_SliderFloat(...)`, `GW_ToggleButton(...)`).

## 3. Abstracciones a Extraer de `native-terminal`
El emulador de terminal llevó al límite el rendimiento de dibujado de texto y la gestión de memoria secuencial.

* **Caché Estricto de Glifos (Text Caching):** Dibujar matrices masivas de texto (como un terminal 80x24) ciclo a ciclo destruye los FPS si se invoca la API GDI/Freetype por cada letra. Los trucos de optimización de la terminal (redibujar sólo celdas sucias o cachear la textura entera del texto) deben generalizarse en un componente `GW_TextBuffer` dentro de la librería.
* **Scrollbars e Interacción de Rueda de Ratón:** El motor de scrollback de la terminal depende de la captura del evento de rueda del ratón y el dibujado de un Scrollbar matemático. `libnativegui` necesita un componente genérico `GW_Scrollbar` y exponer los "Mouse Wheel Ticks" en su estructura de eventos global.
* **Control de Cursor Parpadeante (Caret):** La lógica del temporizador para hacer parpadear el guión de la terminal (Text Caret) debería ser parte integral de un futuro widget `GW_InputTextField`, ahorrándole a los desarrolladores tener que usar la función `fmod` sobre los milisegundos del sistema operativo.
