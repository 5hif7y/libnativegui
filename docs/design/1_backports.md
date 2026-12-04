# Reporte de Retroalimentación de Componentes GUI (Backports) a `libnativegui`

Tras analizar los distintos proyectos que hacen uso de `libnativegui` (`FTIRdex`, `native-excalidraw`, `native-terminal`, `native-mail` y `native-notes`), se han identificado múltiples entidades gráficas, primitivas extendidas y funciones auxiliares que han sido re-implementadas en cada proyecto de forma aislada.

Para enriquecer `libnativegui`, se recomienda extraer y generalizar los siguientes componentes para que formen parte del núcleo de la biblioteca:

## 1. Funciones Auxiliares de Dibujo de Texto y Layout
Se ha observado en `FTIRdex`, `native-mail` y otros que se repiten las mismas lógicas para el manejo y truncamiento de texto. Éstas deben pasar a ser primitivas de `libnativegui`:
*   `nui_gfx_draw_text_utf8`: Conversión automática de UTF-8 a Wide-char y dibujado, evitando buffers locales (`wchar_t wbuf[1024];`) en cada aplicación.
*   `GW_DrawTextCentered`: Dado un rectángulo límite (x, y, w, h), medir el texto y dibujarlo centrado. Fundamental para botones.
*   `GW_DrawTextTruncated`: Medir texto y, si excede un límite de ancho, truncarlo añadiendo `"..."`.
*   `GW_DrawImageFit`: Escalado aspect-ratio preservado de imágenes dentro de un rectángulo definido.

## 2. Componentes UI (Widgets Básicos)
Actualmente, las aplicaciones construyen sus interfaces dibujando rectángulos directamente y controlando variables globales. Se recomienda introducir abstracciones para:
*   **Splitters / Paneles Redimensionables:** Lógica repetida en `native-mail` y `FTIRdex` para separar columnas.
*   **Tablas de Datos (Listas):** `FTIRdex` implementa una vista CSV con *scrolling* y columnas. `native-mail` implementa una vista de lista de correos. Esto puede unificarse en una entidad de tabla `GW_TableView` genérica.
*   **Checkbox y Toggles:** `FTIRdex` dibuja manualmente los recuadros con color verde/rojo. 
*   **Dropdowns (Menús Desplegables):** Lógica embebida en `draw_dropdowns` de `FTIRdex` que puede encapsularse.
*   **Botones con estados (Hover/Active):** En `FTIRdex` se gestionan comprobando si se está en proceso (`is_processing`) para cambiar colores.
*   **Barra de Título/Header:** Prácticamente todos usan un `nui_gfx_fill_rect(win, 0, 0, ww, 42, HEADER_COLOR)` en la parte superior.

## 3. Entidades Gráficas Específicas Avanzadas
*   **Zoom Viewer (Visor de Imágenes):** En `FTIRdex` hay un visor de imágenes robusto.
*   **Canvas y Herramientas (Toolbar):** En `native-excalidraw` (`ui_canvas.c`, `ui_toolbar.c`). Estos pueden abstraerse como un `GW_Canvas`.
*   **Área de Texto (Text Area / Scrollable Body):** En `native-mail` y `native-notes` se debe procesar el salto de línea y el *scrolling* (`email_body_scroll_y`). Se necesita un widget `GW_TextArea`.

Integrar todo esto en `libnativegui` evitará la alta repetición de código y acelerará el desarrollo de nuevos proyectos "Native".
