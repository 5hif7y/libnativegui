<!-- nui_rename: skip (this document quotes the old names on purpose) -->
# Esquema de nombres `nui_` (libnativeui) — decidido por el usuario el 2026-12-04

## Origen de los prefijos anteriores

| Prefijo | De dónde salió |
|---|---|
| `GW_` / "LibGW" | Lo inventó Antigravity (Gemini) el 2026-07-03 en la sesión `e88186c7` (GUI-WIN32X11), al crear `gw.h`. El usuario no lo eligió y la sigla nunca se definió. |
| `GWUI_` | La rama `feat/portmaster-ui`, de la sesión Claude `43a5acfc`. |
| `ue_`, `UE_`, `NG_Event` | libnativeueis. |
| `nt_`, `NT_` | libnativetui. |
| `IRenderer`, `Renderer_*`, `Cmd_*`, `RColor`, `RVec2` | native-excalidraw y recreating-learnopengl. No tenían prefijo. |
| `GWR_` | Propuesta de Claude que nunca se aplicó. |

## Regla general

- **Namespace:** `nui` (libnativeui). El repo se llama todavía `libnativegui`; el rename viene después.
- **Funciones:** `nui_<módulo>_<verbo>[_<objeto>]`, en snake_case. Por ejemplo `nui_wsi_create_window` o `nui_rhi_cmd_draw`.
- **Tipos** (struct, typedef y enum): `Nui` + PascalCase.
  - Los tipos centrales de wsi, gfx y evt no llevan el módulo: `NuiWindow`, `NuiEvent`, `NuiFont`, `NuiImage`.
  - Los de los demás módulos sí: `NuiUiContext`, `NuiUiTheme`, `NuiRhiDevice`, `NuiRhiPipelineDesc`, `NuiTuiScreen`, `NuiInputEvent`, `NuiGapBuf`.
- **Macros, constantes y valores de enum:** `NUI_<MÓDULO>_<NOMBRE>`. Por ejemplo `NUI_EVT_KEY_ENTER`, `NUI_EVT_MOD_SHIFT`, `NUI_RHI_BACKEND_SOFTWARE`, `NUI_TUI_ATTR_BOLD`.
- **Internos** (no exportados en headers públicos): `nui__<módulo>_<nombre>`, con doble guion bajo, o `static`.
- **Headers:** planos en `include/`, `nui_<módulo>.h`, más el paraguas `nui.h`. **Fuentes:** `src/nui_<módulo>*.c`.
- **CMake:** las opciones `NATIVEGUI_*` y el target `nativegui` quedan igual hasta el rename del repo. Los targets de módulos nuevos se llaman `nui_input`, `nui_tui` y `nui_rhi`.
- **Hilo y propiedad:** se documentan igual que antes, en el header del módulo.

## Módulos

| Módulo | Prefijo | Qué cubre | Viene de |
|---|---|---|---|
| wsi | `nui_wsi_` | Window system integration: ventanas, backbuffer, tamaño y DPI, cursores, portapapeles, bandeja, menús popup nativos, diálogos (mensajes, archivos), timers, procesos, captura del mouse. | `GW_` de ventana y plataforma |
| gfx | `nui_gfx_` | Dibujo 2D por software: píxeles, líneas, rects, círculos, polígonos, AA, blend, clip, round rect y sombra SDF, texto y fuentes (stb o FreeType), imágenes, SVG. | `GW_` de dibujo y texto, `gw_shapes`, `gw_text_ft` |
| evt | `nui_evt_` | Cola y bucle de eventos: poll, wait y timeout, eventos de usuario, wakeup, backend de eventos enchufable, tipos de evento, teclas y modificadores. | `GW_` de eventos, `GW_SetEventBackend`, `GW_WakeupWindow` |
| ui | `nui_ui_` | Widgets en modo inmediato y tema. | `GWUI_` |
| gapbuf | `nui_gapbuf_` | Gap buffer de texto, genérico. | `gw_gapbuffer` |
| rhi | `nui_rhi_` | Render hardware interface: API explícita (device, buffers, texturas, pipelines, command buffers, submit, present) y la capa 2D `nui_rhi2d_` sobre ella. | `IRenderer` |
| input | `nui_input_` | Entrada cruda del SO y la terminal (libnativeueis): consola Win32, parser VT/xterm, ratón, señales. El puente al bucle de eventos se llama `nui_input_evt_backend`. | `ue_`, `UE_`, `NG_Event` |
| tui | `nui_tui_` | Pantalla de celdas, render diferencial, widgets de terminal (libnativetui). | `nt_` de pantalla y render |
| cli | `nui_cli_` | Helpers de terminal y CLI sin estado de pantalla: buffer de salida, escapes ANSI, OSC 8, wcwidth y ancho de cadena, tamaño de terminal. | `nt_ansi_*`, `NT_Buffer`, `nt_wcwidth` |

## Compatibilidad

Hay otras sesiones que usan `GW_`/`GWUI_`, entre ellas el binding de Odin de Portmaster, que linkea por nombre de símbolo.

- **El núcleo se renombra en `feature/prefix-rename`,** con dos capas de compatibilidad (opción `NATIVEGUI_GW_COMPAT`, ON por defecto):
  1. **Fuente:** `gw.h` y `gw_ui.h` siguen existiendo como headers de compatibilidad. Incluyen `nui.h` y mapean los nombres viejos (macros y `typedef`).
  2. **Link:** se exportan también los símbolos viejos (`GW_*`, `GWUI_*`) como wrappers o alias, para que un FFI como el de Odin, que llama por nombre, siga funcionando.
- **La tabla de mapeo viejo → nuevo es la fuente de verdad,** en `tools/nui_rename/mapping.tsv`. Una herramienta idempotente (`tools/nui_rename/rename.py`) la aplica a cualquier rama y genera la capa de compatibilidad, así que se puede volver a correr después de fusionar ramas `feature/*` que todavía usan `GW_`.
- **Las ramas `feature/*` no se reescriben:** los renombres van como commits nuevos encima, sin force-push. Una rama apilada sobre otra recibe la base por merge.
- **Nada se fusiona a `main`.**

## Cómo quedó el núcleo (`feature/prefix-rename`)

### Headers y fuentes

| Antes | Ahora |
|---|---|
| `include/gw.h` | `include/nui_wsi.h`, `include/nui_gfx.h`, `include/nui_evt.h` (repartido por módulo) y el paraguas `include/nui.h` |
| `include/gw_ui.h` | `include/nui_ui.h` |
| `include/gw_internal.h` | `include/nui_internal.h` |
| `include/gw_gapbuffer.h` | `include/nui_gapbuf.h` |
| `src/gw_win32.c`, `gw_win32_ext.c`, `gw_x11.c`, `gw_x11_ext.c`, `gw_x11_dialogs.c` | `src/nui_wsi_win32.c`, `nui_wsi_win32_ext.c`, `nui_wsi_x11.c`, `nui_wsi_x11_ext.c`, `nui_wsi_x11_dialogs.c` |
| `src/gw_draw.c`, `gw_shapes.c`, `gw_text_ft.c/.h` | `src/nui_gfx_draw.c`, `nui_gfx_shapes.c`, `nui_gfx_text_ft.c/.h` |
| `src/gw_events.c` | `src/nui_evt_backend.c` |
| `src/gw_ui.c`, `gw_gapbuffer.c` | `src/nui_ui.c`, `nui_gapbuf.c` |

`gw.h`, `gw_ui.h`, `gw_internal.h` (y `gw_gapbuffer.h` cuando existe `nui_gapbuf.h`) quedan como headers de compatibilidad generados. `nui.h` incluye todos los headers públicos del núcleo, `nui_ui.h` también.

### Decisiones de la tabla

- **Tipos de evento:** `GW_EVENT_*` pasa a `NUI_EVT_TYPE_*` (como el enum, `NuiEventType`). Con `NUI_EVT_<NOMBRE>` a secas, `GW_EVENT_KEY_DOWN` y la tecla `GW_KEY_DOWN` darían los dos `NUI_EVT_KEY_DOWN`. Así cada grupo de evt tiene su palabra: `TYPE`, `KEY`, `MOD`, `TRAY`, `WHEEL`, `BACKEND` y `USER`.
- **Sin "event" redundante en evt:** `GW_WaitEvent` → `nui_evt_wait`, `GW_PollEvent` → `nui_evt_poll`, `GW_WaitEventTimeout` → `nui_evt_wait_timeout`, `GW_PostUserEvent` → `nui_evt_post_user`. Sigue la línea de los nombres fijos `nui_evt_wakeup` y `nui_evt_set_backend`.
- **Por módulo:** timers, portapapeles, cursores, DPI, procesos, `GW_Free`, `GW_UTF8ToWide` y `GW_WideToUTF8` van a wsi. El modo de rueda (`nui_evt_set_wheel_mode`, `NUI_EVT_WHEEL_*`) y las acciones de bandeja (`NUI_EVT_TRAY_*`, datos del evento) van a evt. Los cursores son `NUI_WSI_CURSOR_*`.
- **Internos:** los de `nui_internal.h` y los `static` de cada fuente llevan `nui__<módulo>_`, por ejemplo `nui__gfx_blend_pixel`, `NUI__WSI_WM_TRAY` o `nui__evt_native_poll_event` (este último, igual que en `feature/event-backend`).
- **Macros de build:** `GW_X11_EXTERNAL_DIALOGS`, `GW_USE_FREETYPE` y `GW_USE_HARFBUZZ` pasan a `NUI_WSI_X11_EXTERNAL_DIALOGS`, `NUI_GFX_USE_FREETYPE` y `NUI_GFX_USE_HARFBUZZ`. Las opciones de CMake no cambian.
- **Variables de entorno:** `GW_FONT`, `GW_TEST_FONT`, `GW_TEST_LIGA_FONT`, `GW_TEST_BITMAP_FONT`, `GW_TEST_VERBOSE` y `GW_SHELL` pasan a `NUI_FONT`, `NUI_TEST_FONT`, `NUI_TEST_LIGA_FONT`, `NUI_TEST_BITMAP_FONT`, `NUI_TEST_VERBOSE` y `NUI_SHELL`.
  - Cada lectura prueba primero el nombre `NUI_*`. Si no está o está vacío, usa el `GW_*` viejo, así que los scripts que exportan `GW_FONT` o `GW_TEST_FONT` siguen andando.
  - `rename.py` no las toca: el cambio está hecho a mano en cada rama que las lee. El núcleo y los tests de base están en `feature/nui-env`; el resto, en la rama de cada test o ejemplo.
- **No se renombran:**
  - el átomo X11 `"GW_CLIPBOARD"`;
  - los nombres de archivo de los tests (`examples/gw_*_test.c`), salvo `gw_event_backend_test.c`, que pasa a `nui_evt_backend_test.c` como en su rama;
  - Wagner (mygraph, menu, x11_compat…), que sigue usando los nombres `GW_` a través de `gw.h`.
- **`small_font`:** el parámetro `small` de `nui_ui_create` se llama `small_font`, porque `small` es una macro de `<windows.h>` (`rpcndr.h`) y `nui.h` ahora mete `nui_ui.h` en fuentes Win32.

### Capa de compatibilidad

- **Fuente:** `gw.h`, `gw_ui.h` y `gw_internal.h` son sólo headers y están siempre, porque la libgraph de Wagner incluye `gw.h`. Mapean con `#define` las funciones y constantes, y con `typedef` los tipos. Los tags (`struct GW_Window`) no tienen alias: el código viejo usa los typedef.
- **Link:** con `NATIVEGUI_GW_COMPAT` (ON por defecto) la biblioteca compila `src/nui_gw_compat.c`. Ese archivo tiene un wrapper `GW_*`/`GWUI_*` por cada función pública, que llama a la nueva, y define `NATIVEGUI_GW_COMPAT=1` para quien linkea. Se compila sin `gw.h`: si no, sus macros renombrarían los wrappers.
- **Prueba:** `examples/gw_compat_test.c` usa sólo nombres viejos a través de los headers de compatibilidad. Después quita las macros y declara a mano algunos prototipos `GW_*`/`GWUI_*`, como hace un FFI. Así llama a los símbolos exportados, también con structs por valor.

## Cómo usar `tools/nui_rename/rename.py`

```
python tools/nui_rename/rename.py             # aplica la tabla a este árbol
python tools/nui_rename/rename.py --check     # no cambia nada; exit 1 si queda algo viejo
python tools/nui_rename/rename.py --dry-run   # muestra qué cambiaría
python tools/nui_rename/rename.py --root DIR  # otro árbol (otro worktree)
python tools/nui_rename/rename.py --no-git    # mueve archivos sin git mv
python tools/nui_rename/test_rename.py        # tests de regresión de la herramienta (sólo stdlib)
```

**Qué hace una pasada:**

1. Mueve los archivos de la tabla (`git mv` si están versionados).
2. Renombra identificadores, por palabra completa, en `.c`, `.h`, `CMakeLists.txt`, `*.cmake` y `Makefile`. En los `.md` sólo toca los code spans y los bloques de código.
3. Migra los headers viejos que todavía tienen declaraciones:
   - `gw.h` se reparte por el módulo de lo que declara cada bloque, entre `nui_wsi.h`, `nui_gfx.h`, `nui_evt.h` y `nui_evt_backend.h`;
   - `gw_ui.h`, `gw_internal.h` y `gw_gapbuffer.h` van a su header `nui_`.
   Una declaración adelantada suelta (`typedef struct NuiImage NuiImage;`) va al primer header creado en esa pasada que la usa, aunque otro de los destinos ya exista (por ejemplo, `nui_evt_backend.h` de `feature/event-backend`). Un header que ya existía no cede ni recibe declaraciones adelantadas.
   Si el header nuevo ya existe, sólo agrega lo que le falta. Si una declaración existe con otro código (por ejemplo, un enum con un valor nuevo), la informa como conflicto y sale con 2. Las demás declaraciones igual se mueven, y el header viejo queda hasta que la unas a mano.
4. Genera la capa de compatibilidad: los headers viejos como headers de compatibilidad, `nui.h` (si falta, o le agrega includes), `src/nui_gw_compat.c` y el bloque `NATIVEGUI_GW_COMPAT` en `CMakeLists.txt`, después de `add_library(nativegui …)`.

**Es idempotente:** sobre un árbol ya renombrado no cambia nada. Los archivos generados sólo se reescriben si cambia su contenido.

**No toca:**
- headers de terceros (`stb_*`, `nanosvg*`, `dirent.h`);
- los archivos de Wagner en `src/` e `include/`;
- `tools/nui_rename/`;
- archivos con `nui_rename: skip` en sus primeras 20 líneas (este documento, `examples/gw_compat_test.c`);
- archivos generados por la herramienta;
- texto entre una línea con `nui_rename: off` y otra con `nui_rename: on` (el bloque de CMake está así).

**`--check`** sirve en CI y antes de commitear. Avisa si:
- queda un nombre viejo fuera de la capa de compatibilidad;
- un archivo de la tabla no se movió;
- un header viejo todavía tiene declaraciones;
- un archivo generado está desactualizado.

### Agregar nombres

Agregá una fila a `tools/nui_rename/mapping.tsv` con las columnas `old`, `new`, `module`, `kind` y, si hace falta, `home` y `note`. Los `kind` están explicados en la cabecera del archivo. Después corré la herramienta. Una función nueva con `kind` `func` también recibe su macro en el header viejo y su wrapper exportado.

La tabla incluye los nombres de todas las ramas `feature/*`, no sólo los de este núcleo: `GW_ShowSaveFileDialogEx`, `GW_FillRoundRectWithShadow`, `GW_WakeupWindow`, el backend de eventos, los widgets nuevos de `GWUI_` y el gap buffer. Las filas de un nombre que todavía no está en el árbol no hacen nada. Los nombres de evt son los fijos de AGENT-RULES. Los de gapbuf (`NuiGapBuf`, `nui_gapbuf_*`) tienen que coincidir con el rename de `feature/ui-widgets`.

### Fusionar `feature/prefix-rename` con ramas que todavía usan `GW_`

**Ya se hizo en `main`** (`14b9ef4`, 2026-12-04): las 20 ramas de trabajo, con `feature/prefix-rename` al final, siguiendo estos pasos. El procedimiento sigue sirviendo para fusionar en `main` una rama vieja que todavía use `GW_`: en el paso 1, "el lado de los nombres viejos" es el de esa rama.

Probado con `tmp/integ-1`, las 14 ramas ya fusionadas: `git merge feature/prefix-rename` da conflicto en 14 archivos. Son `CMakeLists.txt`, `Makefile`, `README.md`, `examples/gw_ui_demo.c`, `gw.h`, `gw_ui.h`, `gw_internal.h` y siete `src/nui_*.c`; git sigue los archivos movidos.

1. **En cada archivo en conflicto, quedate con el lado de los nombres viejos,** el que trae las features. Si la rama de integración es la tuya: `git checkout --ours -- $(git diff --name-only --diff-filter=U)`. Si estás en `feature/prefix-rename` y fusionás una rama: `--theirs`. En `gw.h`, `gw_ui.h` y `gw_internal.h` el lado de `feature/prefix-rename` es un header generado, así que no se pierde nada.
2. **Corré `python tools/nui_rename/rename.py`.** Esto:
   - renombra lo que llegó con nombres viejos;
   - pasa a `nui_wsi.h`, `nui_gfx.h`, `nui_evt.h`, `nui_ui.h` y `nui_internal.h` las declaraciones que les faltan, al final, antes del `extern "C"` de cierre;
   - crea `nui_evt_backend.h` si hace falta;
   - regenera la capa de compatibilidad.
3. **Si informa conflictos, unilos a mano.** En la prueba hubo uno: `struct NuiWindow`, que en `feature/win32-wakeup` ganó `wakeup_pending`. Las demás declaraciones ya se movieron. Uní a mano cada declaración informada en su header `nui_`, borrá el header viejo (`git rm include/gw_internal.h`) y volvé a correr la herramienta, que lo regenera como header de compatibilidad.
4. **Volvé a aplicar los retoques a mano de `feature/prefix-rename`** que estaban en esos archivos. Están en `git diff feature/prefix-rename -- <archivo>`:
   - en el `README.md`, la estructura del proyecto;
   - en el `Makefile`, `nui_gw_compat.obj`;
   - en `nui_wsi_x11_dialogs.c`, un mensaje.
5. **Corré `python tools/nui_rename/rename.py --check`**, compilá en Win32 y X11, y corré `ctest`.

**Resultado de la prueba:** el árbol quedó igual al de correr la herramienta directo sobre `tmp/integ-1`. Sólo cambiaron el orden y los comentarios de los headers repartidos. Ese árbol compila en Win32 y X11. `ctest` da 15/15 en Win32, con `gw_compat_test` incluido. En X11 da 13/13: no se corrieron `gw_dialog_test` ni `gw_save_ext_test`, porque mapean diálogos.

**Fuera de esta tabla:** las ramas de módulos (`nui_rhi`, `nui_input`, `nui_tui`/`nui_cli`, el backend de evt con los campos `poll_event`/`wait_event`) tienen sus propias tablas. La herramienta no toca esos nombres. Una declaración que esas ramas cambiaron y que sigue vieja en `gw.h` aparece como conflicto en el paso 3.
