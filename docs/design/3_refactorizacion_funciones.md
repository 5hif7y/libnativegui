# Recomendaciones de Refactorización por Patrones Repetidos

Durante el análisis del código de las aplicaciones (especialmente en `FTIRdex` y `native-mail`), se detectaron severos patrones de repetición de código que deberían consolidarse en únicas funciones para mantener el principio **DRY (Don't Repeat Yourself)**.

## 1. Wrappers de Tematización de Interfaz
En `gui_render.c` de `FTIRdex`, se crean macros y funciones locales (`GW_Clear_themed`, `GW_FillRect_themed`, `GW_DrawRect_themed`, etc.) que simplemente invocan a la función original envolviendo el color en `get_theme_color(color)`.
**Solución recomendada:**
En lugar de redefinir primitivas, el gestor de temas de la GUI (si se centraliza en `libnativegui`) debería mantener una paleta global o un contexto, y las funciones de dibujado (ej. `nui_gfx_draw_rect`) podrían usar una bandera interna para autoconvertir los colores según el modo oscuro/claro, o proveer una primitiva `GW_SetTheme(GW_THEME_DARK)` global.

## 2. Abstracción de Vistas Modales / Zoom
Se identificaron 4 funciones gigantes en `FTIRdex` para la vista ampliada:
*   `draw_zoom_image`
*   `draw_zoom_groups`
*   `draw_zoom_csv`
*   `draw_zoom_menu`

**Patrón repetido en cada una:**
1. Limpiar pantalla: `nui_gfx_clear(win, COLOR_DARK_ZOOM_BG);`
2. Cargar fuente y configurar métricas.
3. Dibujar título superior (`draw_text_button_centered`...).
4. _(Contenido Específico)_
5. Dibujar texto de ayuda en la parte inferior.
6. Liberar fuente e intercambiar buffers (`nui_wsi_present`).

**Solución recomendada:**
Crear una única función de envoltorio (wrapper) que gestione la modalidad:
```c
void draw_modal_view(NuiWindow* win, const char* title, const char* hint, void (*draw_content_cb)(NuiWindow*)) {
    nui_gfx_clear(win, COLOR_DARK_ZOOM_BG);
    // Setup general UI, fuentes, cabecera y pie de página...
    
    // Llamar al contenido interno
    if (draw_content_cb) draw_content_cb(win);
    
    nui_wsi_present(win);
}
```

## 3. Construcción de Menús Desplegables (Dropdowns)
En la función `draw_dropdowns` de `FTIRdex` se observa lo siguiente:
```c
if (active_dropdown == 1) {
    for (int i = 0; i < nsmooth_opts; i++) {
        // Dibuja fondo
        // Dibuja texto
    }
} else if (active_dropdown == 2) {
    for (int i = 0; i < nbaseline_opts; i++) {
        // Dibuja fondo idéntico
        // Dibuja texto idéntico
    }
}
```
**Solución recomendada:**
Crear una única función que reciba los parámetros variables (posición X, número de opciones, función para obtener el nombre, índice seleccionado).
```c
void draw_generic_dropdown(NuiWindow* win, int x_pos, int num_opts, int selected_idx, const char* (*get_name_cb)(int)) {
    for (int i = 0; i < num_opts; i++) {
        int oy = 34 + i * 24;
        nui_gfx_fill_rect(win, x_pos, oy, header_btn_w, 24, COLOR_DARK_HOVER);
        // ... (resto del dibujado)
    }
}
```
