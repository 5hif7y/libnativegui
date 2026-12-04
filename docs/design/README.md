# Documentos de diseño

Propuestas de diseño para libnativegui escritas mientras se usaba la librería en otros proyectos (FTIRdex, native-excalidraw, native-terminal, native-mail, native-notes). Se conservan **tal como se escribieron**. Sólo se habrían corregido enlaces rotos, pero no tenían ninguno.

Origen:

- `1_*` … `12_*` y `COMPARATIVA_Nakst_vs_LibNativeGUI.md` salen de `LNUI-10-libnativegui-backport` (2026-08-08). Se escribieron contra `main` (`d2ffd08`), antes de `feat/portmaster-ui`.
- `LibNativeGui_Backports.md` sale de `LNUI-06-native-excalidraw/Docs` (2026-07-24). Es la lista de carencias que encontraron native-excalidraw y native-terminal.
- `13_carencias_app_escritorio.md` (2026-12-04) es la lista de carencias que encontró una app de escritorio en Odin que usa la librería por FFI. Se escribió contra `5668cf8`.
- `14_pedidos_app_explorador.md` (2026-12-04) se escribió contra `feat/portmaster-ui` (`5668cf8`), desde una app de escritorio tipo explorador. Ya compara cada pedido con las ramas `feature/*`.

## Cómo leerlos hoy

Mucho de lo que piden ya existe en `feat/portmaster-ui`:

- en `nui.h`: UTF-8, métricas, blend, rectángulos redondeados, rueda, modificadores, timers, clip y cursores;
- en `nui_ui.h`/`nui_ui.c`: widgets en modo inmediato.

**Decisión de API:** el modo inmediato de la librería es `GWUI_*` (`nui_ui.h`), no el espacio `GW_IM_*` que propone el doc 2. Los structs `GW_Button`, `GW_Table`, `GW_Splitter`, `GW_Scrollbar` y `GW_ComboBox`, y las funciones `GW_DrawAndHandle*` de los docs 6–8, son propuestas. Lo que falte se agrega como widgets `GWUI_*` en `feature/ui-widgets`, no con esos nombres.

En la columna **Estado** del índice:

- ✅ hecho;
- 🟡 en parte;
- ⏳ pendiente, con la rama `feature/*` que lo cubre.

## Índice

| Documento | Tema | Estado frente al código actual |
|---|---|---|
| [1_backports.md](1_backports.md) | Primitivas de texto e imagen y widgets básicos que se repiten en las apps. | 🟡 Hechos:<br>• `nui_gfx_draw_text_utf8`/`nui_gfx_measure_text_utf8`.<br>• Texto centrado y truncado con "...", vía `nui_ui_draw_text` y `NUI_UI_ALIGN_CENTER`.<br>• Checkbox, toggle, botones con hover/pressed y dropdown: `nui_ui_checkbox`, `nui_ui_toggle`, `nui_ui_button(Ex)`, `nui_ui_select`.<br>⏳ `feature/ui-widgets`: `GW_DrawImageFit`, splitter, tabla, visor con zoom y `TextArea`.<br>⏳ `feature/irenderer`: `GW_Canvas`. |
| [2_rearquitecturacion_agnostica.md](2_rearquitecturacion_agnostica.md) | Capas: núcleo de ventanas y dibujo, más módulos IMGUI y retenido opcionales. | 🟡 El núcleo es `nui.h` y el módulo IMGUI existe como `nui_ui.h` (`GWUI_*`), en lugar de `GW_IM_*`. El modo retenido sigue siendo `menu.h` (Wagner); su refactor a objetos no tiene rama asignada. |
| [3_refactorizacion_funciones.md](3_refactorizacion_funciones.md) | Wrappers `*_themed`, vista modal y dropdown genérico (FTIRdex). | 🟡 Los widgets ya tienen tema (`NuiUiTheme`, `nui_ui_set_theme`) y el dropdown genérico es `nui_ui_select`.<br>⏳ `feature/ui-widgets`: el tema global para las primitivas (en lugar de los `*_themed`) y el patrón modal. |
| [4_dependencia_opcional_ueis.md](4_dependencia_opcional_ueis.md) | Backend de eventos enchufable, para que `libnativeueis` sea opcional. | ⏳ `feature/event-backend`: `NuiEventBackend` + `nui_evt_set_backend`, más `ueis/` como librería opcional. |
| [5_extraccion_ui_shadows.md](5_extraccion_ui_shadows.md) | Rectángulo redondeado con sombra por SDF (`ui_toolbar.c` de native-excalidraw). | 🟡 Hechos: blend alfa y rectángulos redondeados AA (`nui_gfx_fill_rect_blend`, `nui_gfx_fill_round_rect`, `nui_gfx_draw_round_rect`).<br>⏳ `feature/shapes-sdf`: `nui_gfx_fill_round_rect_with_shadow`. |
| [6_refactorizacion_botones.md](6_refactorizacion_botones.md) | Botón como struct, con dibujo e interacción juntos. | ✅ Lo reemplazan `nui_ui_button`/`nui_ui_button_ex` y, para widgets propios, `nui_ui_interact` + `NuiUiRect`. El struct `GW_Button` no se adopta.<br>⏳ `feature/ui-widgets`: el hit-test genérico de FTIRdex (`GW_Rect`/`IsPointInRect`). |
| [7_refactorizacion_tablas.md](7_refactorizacion_tablas.md) | Tabla genérica con columnas, cebra, scroll y callback por celda. | 🟡 Hoy las listas simples se arman con `nui_ui_begin_scroll` + `nui_ui_row` + `nui_ui_selectable`.<br>⏳ `feature/ui-widgets`: la tabla con columnas. |
| [8_refactorizacion_paneles_scroll.md](8_refactorizacion_paneles_scroll.md) | Splitter, scrollbar y combobox. | 🟡 El scrollbar está dentro de las áreas de scroll de GWUI (rueda y arrastre del thumb) y el combobox es `nui_ui_select`, con el popup dibujado encima.<br>⏳ `feature/ui-widgets`: el splitter. |
| [9_reutilizacion_irenderer.md](9_reutilizacion_irenderer.md) | Mover `IRenderer.h` (vtable de native-excalidraw) a la librería. | ⏳ `feature/irenderer`: `include/` + `src/renderer/` (software; Vulkan, stub). |
| [10_plan_learnopengl_irenderer.md](10_plan_learnopengl_irenderer.md) | Recrear LearnOpenGL sobre `IRenderer`. | ⏳ `feature/examples-learnopengl`, que depende de `feature/irenderer`. |
| [11_analisis_arquitectura_explicita.md](11_analisis_arquitectura_explicita.md) | Análisis: de un renderer inmediato a uno explícito (command buffers). | ⏳ `feature/irenderer`, como `IRenderer_Explicit` experimental. |
| [12_diseno_irenderer_explicito.md](12_diseno_irenderer_explicito.md) | Diseño del `IRenderer` explícito para Vulkan, GL4 y GL1. | ⏳ `feature/irenderer`. Antes de fusionar hay que unificar las tres variantes de `IRenderer` (la de surf-WPE, `IRenderer.h` e `IRenderer_Explicit`). |
| [13_carencias_app_escritorio.md](13_carencias_app_escritorio.md) | Lo que una app de escritorio en Odin (por FFI) tuvo que resolver con Win32 por su cuenta, más los widgets que armó a mano. | 🟡 Hechos, en `feature/ui-widgets`: el modal (`nui_ui_begin_modal`) y la tabla (`nui_ui_begin_table`).<br>⏳ Sin rama:<br>• handle nativo, instancia única, posición de la ventana, siempre encima;<br>• notificación desde la bandeja, `nui_wsi_show_message_box` todo en UTF-8, `GW_OpenURL`;<br>• menú con tildes, deshabilitados y submenús, tema del sistema;<br>• `GWUI_PeekRect`, `GWUI_RestRect`, árbol de tres estados, tooltip, barras apiladas. |
| [14_pedidos_app_explorador.md](14_pedidos_app_explorador.md) | Lo que una app tipo explorador (árbol + visor de código) construyó por su cuenta sobre `gw`/`nui_ui`, y lo que le va a hacer falta. | 🟡 Hechos en ramas: `nui_ui_splitter`, visor de imágenes, `nui_evt_wakeup` y diálogo de guardar.<br>⏳ Sin rama:<br>• árbol y lista virtualizados, `GWUI_CodeView`;<br>• scroll hasta un elemento, clip anidado, cursor pedido por frame;<br>• tooltips, menú contextual, docking;<br>• diálogo de carpeta, portapapeles HTML, drag & drop. |
| [COMPARATIVA_Nakst_vs_LibNativeGUI.md](COMPARATIVA_Nakst_vs_LibNativeGUI.md) | Comparación con la UI del tutorial de nakst (luigi). | Es un análisis y no pide cambios. Desde entonces la librería sumó una capa en modo inmediato (`GWUI_*`). Las demos inspiradas en luigi van a `examples/luigi` (`feature/examples-luigi`). |
| [LibNativeGui_Backports.md](LibNativeGui_Backports.md) | Carencias encontradas por native-excalidraw y native-terminal. | 🟡 Hechos:<br>• Modificadores en `NuiEvent`, como máscara `mod` con `NUI_EVT_MOD_*` en lugar de `bool ctrl/shift/alt`.<br>• Blend alfa, rectángulos redondeados y toggle (`nui_ui_toggle`).<br>• Rueda (`NUI_EVT_TYPE_MOUSE_WHEEL`, 120 por muesca), scrollbars (áreas de scroll GWUI) y caret que parpadea (`nui_ui_text_input` + `nui_wsi_set_timer`).<br>• Caché de glifos ASCII en `nui_gfx_draw.c`.<br>Parciales:<br>• Fuentes de respaldo: `nui_gfx_load_font` prueba una lista fija y los diálogos X11 buscan `$GW_FONT`, DejaVu, Noto o Liberation. No hay nombres genéricos (`sans-serif`, `monospace`) y no tiene rama asignada.<br>• Slider: `NuiUiContext` no lo trae. `examples/luigi` lleva uno local sobre `nui_ui_interact`; podría ir a `feature/ui-widgets`.<br>⏳ `feature/shapes-sdf`: sombras SDF.<br>⏳ `feature/text-freetype`: backend FreeType/HarfBuzz opcional.<br>⏳ Sin rama: `GW_TextBuffer` (celdas sucias). |

## Qué no se trajo

- **`nakst-comparative/`:** HTML y assets del tutorial de nakst. Es contenido de terceros que sólo se usó como referencia para la comparativa.
- **Los demás `.md` de `LNUI-06-native-excalidraw/Docs`:**
  - `Algorithms.md`, `Architecture.md` y `DataStructures.md` documentan la app, no la librería;
  - `dgtlgrove_*` y `solid_alloy_*` son artículos web de terceros convertidos a Markdown.
