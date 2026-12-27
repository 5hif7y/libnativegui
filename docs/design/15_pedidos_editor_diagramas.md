# Pedidos de un editor de diagramas

Escrito mientras se usaba la librería (`main`, `dcc0caf`) en un editor de
diagramas escrito en Odin (bindings propios en `src/nui`):

- ventana con ribbon estilo Office (pestañas, grupos, botones grandes y chicos,
  backstage), construido con `nui_ui_interact` + `nui_gfx`;
- canvas que dibuja páginas con shapes vectoriales: paths con arcos y Bézier,
  rellenos, conectores con flechas, texto por shape;
- diagramas P&ID de prueba (refrigeración, hidroponía, refinería de bauxita
  y fundición de aluminio), que exigen líneas punteadas, etiquetas rotadas y
  texto en varios idiomas.

## 1. Implementado en ramas `feat/*` (este pedido)

| # | Necesidad | Rama | API | Test |
|---|---|---|---|---|
| 1 | Líneas de señal / patrones de línea (`LinePattern`): guiones, puntos, guión-punto que continúen a través de los vértices | `feat/dashed-polyline` | `nui_gfx_draw_polyline_aa(win, xy, n, thickness, color, dash, dash_count, dash_offset)` | `examples/nui_gfx_polyline_test.c` (19 checks) |
| 2 | Texto rotado: etiquetas verticales de swimlanes, rótulos sobre tramos verticales de tubería, shapes con `Angle` | `feat/rotated-text` | `nui_gfx_draw_text_utf8_rotated(win, font, x, y, angle_deg, anchor_x, anchor_y, text, color)` | `examples/nui_gfx_text_rotated_test.c` (10 checks) |
| 3 | Fuente de respaldo: los documentos en chino salían como cajas `.notdef` | `feat/font-fallback` | `nui_gfx_set_font_fallback`, `nui_gfx_font_has_glyph`, `nui_gfx_load_fallback_font` | `examples/nui_gfx_font_fallback_test.c` (8 checks) |
| 3b | Tamaño de fuente em: los documentos dan el tamaño en puntos = cuadro em, y `nui_gfx_load_font` toma alto ascent−descent (con Segoe UI el texto salía ~25 % más chico de lo pedido) | `feat/font-em-size` | `nui_gfx_load_font_em(path, em_px)`, `nui_gfx_load_fallback_font_em(em_px)` | `examples/nui_gfx_font_em_test.c` (7 checks) |
| 3c | Instancia única: abrir un archivo desde el Explorador o la línea de comandos con el editor ya abierto debe pasarlo a esa ventana y traerla al frente, no abrir otra | `feat/single-instance` | `nui_wsi_claim_instance(app_id)`, `nui_wsi_register_instance_window(win, app_id)`, `nui_wsi_send_to_instance(app_id, msg, timeout_ms)`, evento `NUI_EVT_TYPE_INSTANCE_MESSAGE`; en X11 la primera instancia es dueña de la selección `_NUI_INSTANCE_<app_id>` | `examples/nui_wsi_single_instance_test.c` (17 checks) |
| 3d | Pantalla completa real del SO para presentar: el editor ya oculta su propio chrome (modo presentación in-app), pero falta un fullscreen borderless que cubra el monitor, oculte barra de tareas y bordes, y restaure tamaño/posición al salir | `feat/fullscreen` | `nui_wsi_set_fullscreen(win, fullscreen)`, `nui_wsi_is_fullscreen(win)`; Win32 guarda estilo + `WINDOWPLACEMENT` y va borderless al rect del monitor; X11 vía EWMH `_NET_WM_STATE_FULLSCREEN` | `examples/nui_wsi_fullscreen_test.c` (9 checks) |
| 3e | Imprimir en la impresora del SO: el editor rasteriza cada página con `nui_gfx` a un buffer ARGB y necesita enviarla a una impresora (diálogo nativo + DC de impresión), no sólo exportar a PDF | `feat/print` | `nui_wsi_print_begin_dialog(win, &job)` / `nui_wsi_print_begin_device(device, &job)`, `nui_wsi_print_run(&job, name, output_file, page_cb, user)`, `nui_wsi_print_cancel(&job)`; Win32 `PrintDlg` + DC GDI (`StartDoc`/`StartPage`/`StretchDIBits`/`EndPage`/`EndDoc`), cada página escalada al área imprimible respetando el aspecto; X11 pendiente (stubs) | `examples/nui_wsi_print_test.c` (imprime a "Microsoft Print to PDF" a un archivo y verifica el PDF; SKIP si no está) |

`feat/diagram-editor` junta las tres (más este documento) y es la que usa
el editor. Con las tres juntas: los 16 tests headless de
`ctest -LE visible` pasan en Windows (MSVC). No se probó en X11.

Notas de diseño:

- **Polilínea**: cada tramo dibujado es un segmento con extremos redondos
  (`nui_gfx_draw_line_aa`), así que las uniones son redondas; con color
  translúcido la unión se mezcla dos veces. Un guión de largo 0 es un punto.
- **Texto rotado**: rasteriza la línea en un canvas (sirve para stb_truetype
  y FreeType por igual) y la remuestrea con bilineal; positivo = horario en
  pantalla. Coste: un canvas temporal por llamada (un cache por string sería
  la mejora natural si se usa mucho).
- **Instancia única** (Win32): mutex con nombre `Local\nui_instance_<id>`;
  la primera instancia publica su HWND en un file mapping
  `Local\nui_window_<id>` y recibe `WM_COPYDATA` (`dwData` = "NUI1"); el
  emisor llama `AllowSetForegroundWindow` para que el receptor pueda pasar
  al frente. En X11 todavía no existe (`claim` devuelve -1).
- **Fallback**: sólo en el camino stb_truetype; una fuente FreeType ignora su
  fallback por ahora (con HarfBuzz habría que segmentar en runs por fuente).
  La cadena se recorre por carácter; el kerning sólo aplica entre glifos de
  la misma fuente.

## 2. Lo que todavía falta (resuelto del lado de la app o pendiente)

| # | Necesidad | Workaround en el editor | Propuesta |
|---|---|---|---|
| 4 | Uniones y remates de línea (miter/bevel, butt/square) | uniones redondas | parámetro `join`/`cap` en la polilínea |
| 5 | Relleno con gradiente y transparencia por shape (`FillFormat` Gradient) | color sólido | `nui_gfx_fill_polygon_gradient` (lineal/radial) |
| 6 | Arcos y Bézier como primitivas | se teselan en Odin | `nui_gfx_path_*` (move/line/cubic/arc + fill/stroke) |
| 7 | Tooltips | — | `nui_ui_tooltip(ui, rect, text)` |
| 8 | Popups anclados a un rect (galerías, split buttons, menú de color) | `nui_wsi_show_popup_menu` en el puntero | `nui_ui_begin_popup_at(ui, id, anchor_rect)` |
| 9 | Key tips (Alt + letra) para el ribbon | — | evento de Alt suelto + overlay de letras |
| 10 | Repintado parcial / GPU para páginas grandes con zoom | repintado completo por software | rect sucio en `nui_wsi_present`, o `nui_rhi2d` |
| 11 | FreeType + fallback | — | ver nota de la tabla 1 |
