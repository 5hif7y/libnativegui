# Pedidos de una app de escritorio tipo explorador

Escrito mientras se usaba la librería (`feat/portmaster-ui`, `5668cf8`) en una
aplicación de escritorio de tipo explorador:

- un árbol de navegación grande a la izquierda;
- un visor de código con colores e hipervínculos a la derecha;
- búsqueda con lista de resultados.

Más adelante va a necesitar documentos en pestañas, grillas de datos, un
editor hex, un visor de imágenes y paneles de depuración.

La app **no modificó la librería**. Lo que faltaba lo resolvió en su propio
código, sobre `gw` y `nui_ui`:

- la sección 1 lista esas piezas, que son candidatas a pasar a la librería;
- la sección 2 lista lo que todavía va a hacer falta.

La columna **Estado** compara con las ramas remotas al 2026-12-04:
`feature/ui-widgets` (`8148c88`), `feature/save-dialog-ext`,
`feature/win32-wakeup` y `feature/prefix-rename`.

## 1. Lo que la app tuvo que construir

| # | Qué hizo la app | Propuesta para la librería | Estado |
|---|---|---|---|
| 1 | **Árbol virtualizado** sobre `nui_ui_begin_scroll` + `nui_ui_interact`, con miles de nodos. Hace esto:<br>• aplana los nodos abiertos en filas y dibuja solo las visibles;<br>• dibuja la flecha con `nui_gfx_fill_polygon`;<br>• abre y cierra un nodo con la flecha o con doble click;<br>• sangra cada nivel y dibuja ícono, selección y hover. | `GWUI_Tree` virtualizado. Los datos quedan en la app, que da por fila nivel, si tiene hijos, si está abierta, ícono y texto. El widget devuelve click, doble click y apertura o cierre. | ⏳ No existe |
| 2 | **Llevar el scroll hasta un elemento** (navegar a un nodo que se acaba de abrir). `nui_ui_set_scroll` recorta contra el alto medido en el frame anterior, así que si la lista acaba de crecer el valor queda corto. La app reintenta con `nui_ui_request_frame` hasta que entra. | Que `nui_ui_set_scroll` se aplique en `nui_ui_end_scroll` con el alto nuevo, o un `GWUI_ScrollIntoView(ui, id, y, h)` | ⏳ No existe |
| 3 | **Lista virtualizada** con filas de dos líneas (título y detalle) e ícono, para resultados de búsqueda y listados largos. El cálculo de las filas visibles está copiado en cada lista. | `GWUI_BeginList(ui, id, r, nrows, row_h, &first, &end)`, o `nui_ui_begin_table` sin encabezado | 🟡 `nui_ui_begin_table` ya virtualiza. Falta poder ocultar el encabezado. |
| 4 | **Visor de código de solo lectura**. Muestra:<br>• tramos de color por línea;<br>• hipervínculos: subrayado al pasar el mouse, cursor de mano, click que navega;<br>• números de línea y la línea actual resaltada;<br>• scroll horizontal.<br><br>Para eso la app hace el hit test de columna a byte en UTF-8 y mide a mano el ancho de carácter de la fuente monoespaciada. | `GWUI_CodeView` de solo lectura. La app entrega por línea el texto y los tramos (color y un id de vínculo opcional). El widget hace el hit test, los números de línea y el scroll en los dos ejes. Es la base del editor de la sección 2. | ⏳ `nui_ui_text_area` es editable pero sin colores, vínculos ni números de línea |
| 5 | **Rueda horizontal**. `nui_ui_begin_scroll` solo desplaza en vertical, así que la app intercepta la rueda horizontal y Shift+rueda antes de `nui_ui_handle_event`. | Scroll horizontal en `nui_ui_begin_scroll`: el ancho del contenido, igual que el alto que ya mide | 🟡 Table y TextArea desplazan en horizontal por dentro. `BeginScroll` todavía no. |
| 6 | **Clip anidado**. La app guarda el rectángulo con `nui_gfx_get_clip_rect` y lo restaura a mano. | `GW_PushClipRect` / `GW_PopClipRect`, con intersección | ⏳ No existe |
| 7 | **Cursor**. gw_ui maneja el cursor, así que la app pone mano o `SIZE_WE` después de `nui_ui_end` y vuelve a la flecha con un flag propio. | `GWUI_SetCursor(ui, cursor)` pedido durante el frame y aplicado en `nui_ui_end` | ⏳ No existe. Verificar que `nui_ui_splitter` ponga `SIZE_WE`. |
| 8 | **Splitter** hecho a mano con `nui_ui_interact`. | — | ✅ `nui_ui_splitter` |
| 9 | **Íconos de tipo de símbolo** (clase, interfaz, struct, enum, método, campo, propiedad, evento, como en el outline de un IDE): una letra centrada en un rectángulo redondeado de color, dibujada a mano en cada lista. | Una variante de `nui_ui_badge` que dibuje en un rectángulo dado, para filas propias, y un juego de íconos vectoriales | 🟡 `nui_ui_badge` va al layout. `nui_gfx_load_svg_from_memory` ya permite íconos SVG. |
| 10 | **Frame y timer del cursor de texto**. La app repite `do { nui_ui_begin … } while (nui_ui_end(ui))`. También crea el timer de parpadeo con `nui_wsi_set_timer` cada 530 ms y lo ignora cuando no hay texto enfocado. | Que gw_ui arranque y pare su propio timer de parpadeo al enfocar y desenfocar texto | ⏳ No existe |
| 11 | **Botones atrás/adelante del mouse**. Llegan como 4/8 y 5/9 según el backend. | `GW_MOUSE_BACK` / `GW_MOUSE_FORWARD`, iguales en Win32 y X11 | ⏳ No existe |
| 12 | **Letras en eventos de teclado**. La app pasa `'a'..'z'` a mayúsculas por las dudas. | Dejar escrito en `nui.h` que las letras llegan como `'A'..'Z'` en todos los backends (X11 ya lo hace desde `251e64e`) | 🟡 Falta documentarlo |
| 13 | **argv en UTF-8 en Windows**, con `CommandLineToArgvW` + `nui_wsi_wide_to_utf8`. | `GW_GetArgsUTF8(&argc)` | ⏳ No existe |
| 14 | **Fuentes del sistema sin fontconfig**. La app prueba variables de entorno, las rutas de cada distro (Arch, Debian, Fedora, FreeBSD) y una búsqueda recursiva. En un Arch sin `ttf-dejavu` no arranca: pasa, por ejemplo, en WSL. | `GW_FindSystemFont(GW_FONT_UI / GW_FONT_MONO)` y una fuente de respaldo embebida opcional, para que siempre haya texto | 🟡 `nui_gfx_load_font` y los diálogos X11 prueban una lista fija. Ver también `LibNativeGui_Backports.md`. |
| 15 | **Captura sin ventana visible**. Con una opción de línea de comandos, la app dibuja un frame y escribe un BMP desde `nui_wsi_get_backbuffer`, para documentación y CI. | `GW_SaveBackbuffer(win, "x.bmp" / ".png")` y una ventana fuera de pantalla que no necesite servidor X, para probar GUIs en CI de Arch y FreeBSD sin `DISPLAY` | ⏳ No existe. Relacionado: `feature/cmake-examples` separa tests visibles de headless. |
| 16 | **HiDPI parcial**. La app escala las fuentes con `nui_wsi_get_dpi_scale`, pero las medidas del tema (`row_height`, `padding`) y las suyas no se escalan. | Tema escalado por DPI (`GWUI_ScaleTheme` o un campo `scale`) y un helper `GWUI_Px(ui, n)` | 🟡 Existe `NUI_EVT_TYPE_DPI_CHANGED`. Falta el escalado del tema. |
| 17 | **Message box mixto**. El título va en UTF-8, y el texto y los botones en `wchar_t`, así que la app convierte con `nui_wsi_utf8_to_wide`. | `GW_ShowMessageBoxUTF8`, como el resto de la API | ⏳ Sigue en `wchar_t` (`nui.h` en ui-widgets) |
| 18 | **IDs de filas virtualizadas**. La app reduce una clave de 64 bits a `NuiUiId` con un hash y un `\| 1` para evitar el 0. | `GWUI_PushIDU64` / `GWUI_GetIDU64` | 🟡 Solo `nui_ui_push_id_int` (int) |

## 2. Lo que va a hacer falta

| Necesidad | Para qué | Estado |
|---|---|---|
| **Editor de código**: selección, caret, folding, búsqueda, resaltado de las apariciones del símbolo bajo el cursor, tooltips, zoom, word wrap, márgenes y selección en bloque | Ver y editar código con colores | 🟡 La base puede ser `nui_ui_text_area` + `NuiGapBuf` + los tramos del punto 4 |
| **Tooltips** con retardo sobre cualquier rectángulo | Símbolos del código, nodos del árbol, celdas | ⏳ No existe |
| **Menú contextual** (click derecho) que abre en la posición del mouse | Árbol, código, grillas | 🟡 Hay menú popup nativo para el ícono de bandeja y `nui_ui_menu_button`. Falta abrir uno en cualquier punto de la ventana. |
| **Barra de menús** (Archivo, Editar, Ver…) con atajos | Ventana principal | 🟡 Parcial con `nui_ui_menu_button` |
| **Pestañas de documentos** cerrables y reordenables, **docking**, paneles flotantes y layouts guardados | Varios documentos abiertos a la vez, paneles laterales | 🟡 `nui_ui_tabs` es un selector simple |
| **Grilla virtualizada completa**: orden al hacer click en el encabezado, filtros, selección múltiple, copiar filas, cientos de miles de filas | Tablas grandes, listas de un depurador | 🟡 `nui_ui_begin_table` ya virtualiza y cambia el ancho de las columnas. Falta orden, selección múltiple y copia. |
| **Editor hex**: grilla monoespaciada virtualizada (offset, hex, ASCII), selección por byte y por nibble, rangos resaltados | Ver y editar archivos binarios | ⏳ No existe. Puede compartir piezas con `GWUI_CodeView`. |
| **Visor de imágenes** con zoom | Previsualizar imágenes embebidas en archivos | ✅ `nui_gfx_load_image_from_memory`, `nui_ui_draw_image_fit`, `nui_ui_wheel_zoom` |
| **Diálogo de carpeta** | Exportar a un directorio | ⏳ No existe. Guardar sí: `nui_wsi_show_save_file_dialog` y `nui_wsi_show_save_file_dialog_ex`. |
| **Portapapeles con HTML** (`CF_HTML` en Win32, `text/html` en X11) | Copiar código con colores | ⏳ Solo hay texto |
| **Drag & drop de archivos** (XDND en X11, `WM_DROPFILES` en Win32) | Abrir archivos arrastrándolos | ⏳ No existe |
| **Despertar el bucle desde hilos de trabajo** | Búsquedas y análisis largos en segundo plano | ✅ `nui_evt_wakeup` (`feature/win32-wakeup`). Verificar también en X11. |
| **Progreso en la barra de tareas** (`ITaskbarList3`; en X11 no hace nada) | Operaciones largas | ⏳ No existe |
| **Directorio de configuración** (`$XDG_CONFIG_HOME`, `%APPDATA%`) | Guardar preferencias | ⏳ No existe. Es un helper chico. |
| **Instancia única** y reenvío de argumentos (named pipe en Windows, socket Unix) | "Abrir con" sobre una ventana ya abierta | ⏳ No existe. Puede quedar en las apps si no encaja en la librería. |
| **Backend Cocoa** | macOS | ⏳ No existe |
| **FreeBSD**: el backend X11 compila con el clang del sistema base y sin headers de Linux | Portabilidad | ⏳ Sin verificar en CI |

## 3. Migración al esquema `nui_`

Las ramas nuevas renombran la API: `nui_rhi`, `nui_gapbuf`, `nui_evt_wakeup` y
`rename.py` en `feature/prefix-rename`. Para que una app fijada en
`feat/portmaster-ui` pueda actualizar sin romperse sirve:

- un header de compatibilidad `nui.h` / `nui_ui.h` mientras dure la transición,
  o que `rename.py` también se pueda correr sobre los programas que usan la
  librería;
- una rama integrada que junte `ui-widgets`, `save-dialog-ext` y
  `win32-wakeup`, para actualizar el submódulo una sola vez.
