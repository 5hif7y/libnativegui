# Refactorización de Botones (De Patrón Manual a Struct)

Tras analizar el código de `FTIRdex` (específicamente en `gui_render.c` y `main.c`), he identificado claramente el patrón que mencionas.

## Identificación del Patrón Actual

Actualmente, no existe una entidad "Botón" en el código. En su lugar, el concepto de botón está fragmentado en dos lugares completamente inconexos:

1.  **Fase de Dibujado (`gui_render.c`)**: Se invoca un rectángulo y luego se superpone texto.
    ```c
    // Ejemplo: Botón "Procesar Espectro"
    nui_gfx_fill_rect(win, x_process, 8, header_btn_w, 26, COLOR_UI_GREEN_BTN);
    draw_text_button_centered(win, ui_font, x_process, 8, header_btn_w, 26, "Procesar Espectro", COLOR_WHITE);
    ```

2.  **Fase de Lógica / Eventos (`main.c`)**: Se comprueban matemáticamente las coordenadas del clic del mouse contra los límites (Bounding Box) dibujados en el paso 1.
    ```c
    // Header Action: Run Spectrum Python Processing pipeline
    if (mx >= x_process && mx <= x_process + header_btn_w && my >= 8 && my <= 34) {
        // ... Lógica del botón ...
    }
    ```

**Problemas de este patrón:**
*   **Código espagueti:** La lógica visual y la de interacción están separadas, lo que facilita errores si cambias la posición de un botón pero olvidas actualizar sus coordenadas de colisión en `main.c`.
*   **Violación DRY:** Se repite la fórmula `mx >= x && mx <= x + w && my >= y && my <= y + h` decenas de veces en el código.
*   **Mantenibilidad nula:** Añadir efectos visuales (hover, animaciones) es insostenible porque cada botón es independiente.

## Propuesta de Refactorización (Struct + Función Integradora)

La mejor manera de refactorizar esto sin perder el estilo de renderizado dinámico es crear una estructura `GW_Button` y centralizar tanto el dibujado como la detección de clics en una única función de API (estilo Immediate Mode GUI).

### 1. Definición del Struct

```c
typedef struct {
    int x;
    int y;
    int w;
    int h;
    const char* label;
    uint32_t bg_color;
    uint32_t text_color;
    uint32_t hover_color;
} GW_Button;
```

### 2. Función Unificada de Dibujo e Interacción

En lugar de separar el evento del dibujo, la función recibe las coordenadas actuales del mouse y el estado del clic. 

```c
// Retorna 1 (true) si el botón fue clickeado en este frame, 0 en caso contrario.
int GW_DrawAndHandleButton(NuiWindow* win, GW_Button* btn, NuiFont* font, int mouse_x, int mouse_y, int mouse_clicked) {
    // 1. Detección de colisión (Hover)
    int is_hover = (mouse_x >= btn->x && mouse_x <= btn->x + btn->w &&
                    mouse_y >= btn->y && mouse_y <= btn->y + btn->h);
    
    // 2. Determinación del color (Aplica color hover si el mouse está encima)
    uint32_t current_bg = is_hover ? btn->hover_color : btn->bg_color;
    
    // 3. Dibujado (usando tus primitivas)
    nui_gfx_fill_rect(win, btn->x, btn->y, btn->w, btn->h, current_bg);
    
    // Asumiendo que GW_DrawTextCentered ya existe (como se sugirió en backports.md)
    draw_text_button_centered(win, font, btn->x, btn->y, btn->w, btn->h, btn->label, btn->text_color);
    
    // 4. Retorno de Interacción
    if (is_hover && mouse_clicked) {
        return 1; // El botón fue accionado
    }
    
    return 0; // No hubo interacción
}
```

### 3. Aplicación en el Bucle Principal (Ejemplo)

Con esta refactorización, el espantoso bloque de `if`s en `main.c` desaparece. Tu ciclo de eventos unificará dibujo y lógica:

```c
// Declaras el botón (puede ser global, local, o dinámico)
GW_Button btn_procesar = { x_process, 8, header_btn_w, 26, "Procesar Espectro", COLOR_UI_GREEN_BTN, COLOR_WHITE, COLOR_UI_GREEN_HOVER };

// En tu bucle de renderizado/eventos (estilo IMGUI)
if (GW_DrawAndHandleButton(app_win, &btn_procesar, ui_font, current_mouse_x, current_mouse_y, mouse_just_clicked)) {
    // Lógica al procesar el espectro
    run_python_pump_events(...);
}
```

Este cambio reducirá drásticamente las líneas de código, unificará el diseño de los botones y eliminará por completo el desajuste entre dónde se dibuja un elemento y dónde reacciona al clic.
