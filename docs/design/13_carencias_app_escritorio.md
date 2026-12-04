# Carencias encontradas por una app de escritorio en Odin

Escrito el 2026-12-04, después de usar la librería en una app de escritorio
escrita en Odin que la llama por FFI. La app usa la base `5668cf8`
(`nui_gfx_fill_polygon`). Tiene:

- una ventana principal con varias páginas, listas en vivo, formularios,
  un árbol de categorías y un mapa vectorial;
- un ícono en la bandeja con menú;
- una ventana chica, siempre encima, que le pide al usuario una decisión;
- avisos del sistema.

Lo que la librería no cubría se resolvió en la app, casi todo con Win32
directo sobre las ventanas que crea la librería. Eso deja a la app atada a
Windows: en X11 esas funciones son stubs. Esta lista es lo que conviene traer
a la librería para que esa capa desaparezca.

Los nombres son los actuales (`GW_*`, `GWUI_*`). Con el renombre a `nui_*`
(`feature/prefix-rename`) valen los equivalentes.

Prioridad para la app:
- **P1**: hoy hay código Win32 en la app por esto.
- **P2**: la app lo resolvió a mano y quedaría mejor en la librería.
- **P3**: estaría bien tenerlo.

## 1. Ventana y sistema (P1)

| Hace falta | Qué hizo la app | Propuesta |
|---|---|---|
| El handle nativo de una `NuiWindow` | Lo busca recorriendo las ventanas de nivel superior (`EnumWindows` / `EnumThreadWindows`) por la clase `LibGW_Class` y el título. `FindWindowW(L"LibGW_Class", L"<título>")` devolvió NULL en la prueba. No se investigó la causa: la creación en `nui_wsi_win32.c` (`CreateWindowExW`) parece normal. | `void* GW_GetNativeHandle(NuiWindow*)`, que devuelva el HWND, o el `Window` en X11. Con eso casi todo lo que sigue sale sin buscar ventanas. |
| Una sola instancia por sesión, y que la segunda abra la primera | Un mutex `Local\<app>`. Si ya existe, busca la ventana y la trae con `ShowWindow` + `SetForegroundWindow`. | `int GW_SingleInstance(const char* key)`: devuelve 0 si ya hay otra, y en ese caso le pide que se muestre (un evento `GW_EVENT_ACTIVATE`, por ejemplo). En X11, con un lock file o una selección. |
| Guardar y restaurar la posición, el tamaño y si está maximizada | `GetWindowPlacement` / `SetWindowPlacement`; la app guarda los valores en un JSON. | `GW_GetWindowPlacement` / `GW_SetWindowPlacement(win, x, y, w, h, maximized)`. El archivo lo sigue escribiendo la app. |
| Ventana siempre encima, sin robar el foco | `SetWindowPos(HWND_TOPMOST, …, SWP_NOACTIVATE)`. | `GW_SetWindowTopmost(win, on)`. En X11, `_NET_WM_STATE_ABOVE`. |
| Notificación del sistema desde el ícono de la bandeja | Arma a mano un `NOTIFYICONDATAW` con el HWND de la ventana dueña y el `uID` del ícono, deduciendo cómo lo registra la librería, y llama a `Shell_NotifyIconW(NIM_MODIFY)` con `NIF_INFO`. Windows 10 lo muestra como toast. | `GW_ShowTrayNotification(NuiTrayIcon*, title_utf8, text_utf8, kind)`, con `kind` info, aviso o error. En Linux, `org.freedesktop.Notifications` si hay D-Bus; si no, nada. |
| Preguntar sí o no | `MessageBoxW` directo. `nui_wsi_show_message_box` existe, pero el título es UTF-8 y el texto y los botones son `wchar_t`, y desde otro lenguaje eso complica la llamada. | Que `nui_wsi_show_message_box` reciba todo en UTF-8, como `nui_wsi_show_open_file_dialog`, y acepte un ícono (pregunta, aviso, error). |
| Abrir una URL o una carpeta con el programa del sistema | `ShellExecuteW("open", …)`. | `int GW_OpenURL(const char* url_or_path)`. En X11, `xdg-open`. |
| La carpeta de configuración del usuario | `%APPDATA%`; en Linux, `~/.config`. | (P3) `char* GW_GetConfigDir(const char* app)`. |

## 2. Bandeja y menú

### Menú con estado (P1)

`nui_wsi_show_popup_menu` sólo acepta textos, con `""` como separador. Al menú de
la bandeja de la app le faltan tres cosas:

- **items tildados**, para mostrar una opción prendida o apagada;
- **items deshabilitados**: una línea de estado hoy se puede clickear;
- **submenús**, como "Pausar ▸ 5 / 15 / 60 min".

Propuesta: un arreglo de `GW_MenuItem { const char* label; int id; int
flags; }` con estas flags, y que la función devuelva el `id` elegido:

- `GW_MENU_CHECKED`
- `GW_MENU_DISABLED`
- `GW_MENU_SEPARATOR`
- `GW_MENU_SUBMENU_BEGIN` y `GW_MENU_SUBMENU_END`

### Tema del sistema claro u oscuro (P2)

La app necesita elegir el ícono de la bandeja según el color de la barra de
tareas. Propuesta:

- `int GW_GetSystemTheme(void)`. En Windows,
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize\SystemUsesLightTheme`.
- Un evento `GW_EVENT_THEME` cuando cambia: `WM_SETTINGCHANGE` con
  `"ImmersiveColorSet"`.

### Panel junto a la bandeja (P3)

Para un panel de ajustes rápidos que aparezca junto al ícono haría falta:

- una ventana sin borde;
- la posición del ícono, con un `GW_GetTrayIconRect` (en Windows,
  `Shell_NotifyIconGetRect`);
- un evento cuando la ventana pierde el foco, para ocultarla.

## 3. gw_ui

| Hace falta | Qué hizo la app | Estado / propuesta |
|---|---|---|
| Modal que capture la entrada (una introducción del primer arranque, sobre la página) | Los clicks pasaban a los botones de abajo. Se resolvió dibujando la introducción **sola**, sin la página. | ✅ Lo cubre `nui_ui_begin_modal` / `nui_ui_end_modal` de `feature/ui-widgets`. |
| Lista en vivo con columnas, selección y orden | `nui_ui_row` + `nui_ui_selectable` por fila. | ✅ `nui_ui_begin_table` de `feature/ui-widgets`. Falta (P3) ordenar al clickear el encabezado: que la tabla devuelva la columna clickeada. |
| Saber el rectángulo de la próxima celda sin consumirla | Una llamada a `nui_ui_next_rect` hecha sólo para medir se comió un lugar de la fila, y los botones que venían después quedaron fuera de la vista. Se cambió por un `nui_ui_space` fijo. | (P2) Un `GWUI_PeekRect` que no avance, o decirlo en el comentario de `NextRect`. |
| "El resto del alto del contenedor", para un área con scroll | Una función de la app, `rest_rect(reserved)`: el alto que queda en el contenedor menos lo que ocupan las filas que siguen. La usan todas las páginas con scroll. | (P2) `GWUI_RestRect(ui, reserved_px)`. |
| Árbol de categorías con checkboxes de tres estados (tildar una categoría cubre a sus hijas) | Sangría y `nui_ui_checkbox` a mano, con el estado mixto calculado por la app. | (P2) `GWUI_TreeNode(ui, label, &open, &check_state)`, con un `check_state` de tres valores. |
| Ayuda al pasar el mouse | Un botón que despliega la ayuda debajo de cada opción. | (P3) `GWUI_Tooltip(ui, text)` para el último widget. |
| Barras apiladas (actividad por intervalo, dos series) | A mano, con `nui_gfx_fill_rect`. | (P3) Un `GWUI_BarChart` simple. |

## 4. Lo que anduvo bien

- El dibujo por software:
  - `nui_gfx_fill_polygon` con antialias (el mapa vectorial);
  - `nui_gfx_draw_line_aa`;
  - los rectángulos redondeados;
  - el texto con stb_truetype.
- Las imágenes desde memoria, incluidos los SVG, para los íconos de la UI y
  de la bandeja.
- Los diálogos de archivo, el portapapeles y los timers.
- `nui_evt_post_user`, para despertar el loop desde los hilos de red.
- `NATIVEGUI_STATIC_CRT`: Odin enlaza con `/MT`.
- El modo inmediato (`GWUI_*`) alcanzó para unas diez páginas sin un
  framework encima, y es simple de usar desde Odin.
- En X11, la app compiló y pasó sus pruebas (WSLg).
