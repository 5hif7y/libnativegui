# Pedidos de un CPU sampling profiler (`lukestackwalker` en Arch Linux)

Escrito al adaptar `5hif7y/lukestackwalker` (CPU sampling profiler con tabla de funciones, visor de código/desensamblado con muestras por línea y grafo de llamadas Graphviz) sobre `libnativegui` en Arch Linux (base `main`, `89c2b23`).

## Implementado en ramas `feat/*`

| # | Necesidad | Rama | API | Test |
|---|---|---|---|---|
| 1 | Descubrimiento de fuentes del sistema en Arch Linux sin `DejaVuSans.ttf` | `feat/x11-system-fonts` | `nui_gfx_find_system_font(NUI_GFX_FONT_UI / MONO)` + fallback en `nui_gfx_load_font` y `nui_wsi_x11_dialogs.c` | `examples/nui_gfx_system_font_test.c` |
| 2 | Teclas de función (`F1`, `F2`, `F5`...) sin colisión con ASCII minúscula | `feat/evt-function-keys` | `NUI_EVT_KEY_F1` (`0x101`) .. `NUI_EVT_KEY_F12` (`0x10C`) en X11 y Win32 | `examples/nui_evt_fkey_test.c` |
| 3 | Barras de calor, splines cúbicas de Graphviz y exportación del Call Graph a PNG | `feat/gfx-gradient-bezier-png` | `nui_gfx_fill_rect_gradient`, `nui_gfx_draw_cubic_bezier_aa`, `nui_gfx_save_png` | `examples/nui_gfx_gradient_bezier_png_test.c` |
| 4 | Selector de carpetas, MessageBox UTF-8, `xdg-open` y `$XDG_CONFIG_HOME` | `feat/wsi-dir-dialog-and-os-helpers` | `nui_wsi_show_open_dir_dialog`, `nui_wsi_show_message_box_utf8`, `nui_wsi_open_url`, `nui_wsi_get_config_dir` | `examples/nui_wsi_os_helpers_test.c` |
| 5 | Barra de menús con estado/atajos, tooltips, scope disabled, spinbox y progreso indeterminado | `feat/ui-menubar-tooltips-controls` | `nui_ui_begin_menubar` / `nui_ui_menu_ex`, `nui_ui_tooltip`, `nui_ui_begin_disabled`/`end_disabled`, `nui_ui_spinbox`, `nui_ui_progress_indeterminate` | `examples/nui_ui_menubar_controls_test.c` |
| 6 | Scroll-into-view diferido, orden por cabecera de tabla, `key_pressed` y viewport 2D | `feat/ui-table-nav-and-scroll2d` | `nui_ui_scroll_into_view`, `nui_ui_table_header_clicked`, `nui_ui_key_pressed`, `nui_ui_begin_scroll_2d`/`end_scroll_2d` | `examples/nui_ui_table_scroll2d_test.c` |
| 7 | Visor de código/desensamblado virtualizado con colores, números de línea, selección/copia y gutter sincronizado | `feat/ui-code-view` | `nui_ui_code_view` (`NuiUiCodeSpan`, `NuiUiCodeLine`, `NuiUiCodeGutterFn`, `NuiUiCodeViewOpts`) | `examples/nui_ui_code_view_test.c` |
