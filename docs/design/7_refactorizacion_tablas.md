# Refactorización de Tablas de Datos a Entidad Reutilizable

Al revisar `gui_render.c` de `FTIRdex`, he podido observar cómo gestionas la visualización de datos estructurados, en particular en dos áreas:

1.  La **Tabla de Grupos Funcionales** (panel izquierdo).
2.  La **Tabla del Visor CSV de Picos y Valles** (visor detallado).

## Identificación del Patrón Actual de Tablas

Al igual que ocurrió con los botones, la "Tabla" en `FTIRdex` no existe como una entidad de datos real. En su lugar, es un concepto visual que armas manualmente fotograma a fotograma utilizando bucles `for`:

*   **Cabeceras Manuales**: Dibujas un gran rectángulo gris oscuro (`COLOR_DARK_HEADER`) y manualmente calculas e insertas el texto de cada columna (`nui_gfx_draw_text`) sumando anchos (`tx + col_width * 2`).
*   **Filas y Celdas Manuales**: Iteras sobre los datos (ej. `csv_rows`), y por cada uno:
    *   Dibujas el fondo de la fila de forma alternada (rayas de cebra) usando la condición matemática `if (i % 2 == 0) { nui_gfx_fill_rect(..., COLOR_DARK_HOVER); }`.
    *   Dibujas el contenido de cada celda manualmente en la posición "X" de cada columna.
*   **Desplazamiento (Scroll) Manual**: Llevas un control de índices de desplazamiento (`csv_horizontal_scroll`, `r_scroll`) y rompes el bucle prematuramente si se sobrepasan los límites de la pantalla (`if (sy + row_height > wh - 80) break;`).

**Inconvenientes de este enfoque:**
*   Cada tabla nueva que necesites en el futuro requerirá reescribir toda esta lógica de bucles y dibujado de "cebras".
*   Las columnas no son redimensionables fácilmente.
*   El manejo del scroll vertical y horizontal no es automático y la lógica está acoplada a la vista (`gui_render.c`) en vez del controlador (`main.c`).

## Propuesta de Formalización a Entidad Reutilizable

Para que estas tablas puedan usarse cómodamente en otros proyectos, `libnativegui` podría beneficiarse de un componente `GW_Table` y `GW_TableColumn`.

### 1. Definición de la Entidad (Estructuras de Datos)

```c
typedef struct {
    const char* header_text;
    int width;              // Ancho actual de la columna
    int alignment;          // 0 = Left, 1 = Center, 2 = Right
    uint32_t header_color;
} GW_TableColumn;

typedef struct {
    int x, y;
    int w, h;
    int row_height;
    
    // Columnas
    GW_TableColumn* columns;
    int num_columns;
    
    // Datos (Callback para abstraer el origen de los datos)
    int num_rows;
    void (*draw_cell_callback)(NuiWindow* win, int row, int col, int cx, int cy, int cw, int ch);
    
    // Estado del Scroll
    int scroll_y; // Índice de la fila superior visible
    int scroll_x; // Desplazamiento horizontal en píxeles
    
    // Estilos
    uint32_t header_bg_color;
    uint32_t row_bg_color_1;
    uint32_t row_bg_color_2; // Para el efecto "cebra"
    uint32_t border_color;
} GW_Table;
```

### 2. Motor Genérico de Renderizado de Tablas

Se crearía una función única que tome esta estructura y haga todo el trabajo pesado:

```c
void GW_DrawTable(NuiWindow* win, GW_Table* table, NuiFont* font) {
    // 1. Dibujar Cabeceras
    nui_gfx_fill_rect(win, table->x, table->y, table->w, table->row_height, table->header_bg_color);
    int current_x = table->x - table->scroll_x;
    
    for (int c = 0; c < table->num_columns; c++) {
        // Cliping para no dibujar fuera de los límites de la tabla
        if (current_x + table->columns[c].width > table->x && current_x < table->x + table->w) {
            draw_text_truncated(win, font, current_x + 10, table->y + 5, 
                                table->columns[c].header_text, 
                                table->columns[c].width - 20, 
                                table->columns[c].header_color);
        }
        current_x += table->columns[c].width;
    }
    
    // 2. Dibujar Filas Visibles (Clipping y Cebras automáticos)
    int sy = table->y + table->row_height;
    int end_row = table->scroll_y + ((table->h - table->row_height) / table->row_height);
    if (end_row > table->num_rows) end_row = table->num_rows;
    
    for (int r = table->scroll_y; r < end_row; r++) {
        uint32_t bg = (r % 2 == 0) ? table->row_bg_color_1 : table->row_bg_color_2;
        nui_gfx_fill_rect(win, table->x, sy, table->w, table->row_height, bg);
        
        current_x = table->x - table->scroll_x;
        for (int c = 0; c < table->num_columns; c++) {
            // Callback: Le pedimos al programa principal que dibuje el contenido de esta celda
            if (table->draw_cell_callback) {
                table->draw_cell_callback(win, r, c, current_x, sy, table->columns[c].width, table->row_height);
            }
            current_x += table->columns[c].width;
        }
        sy += table->row_height;
    }
}
```

### Beneficios

*   **Reusabilidad Absoluta:** Cualquier proyecto futuro puede renderizar listas de datos complejas simplemente definiendo anchos de columna y llenando un struct.
*   **Agnóstico de Datos:** Al usar un *callback* `draw_cell_callback`, la tabla de `libnativegui` no necesita saber qué tipo de datos muestra (strings, números, checkbox, botones). Ella solo te pasa la caja `(cx, cy, cw, ch)` donde debes renderizar tu celda.
*   **Visualización Consistente:** Las rayas de cebra y los cálculos de scroll se automatizan en el núcleo de la biblioteca gráfica.
