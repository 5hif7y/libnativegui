# Nuevos Patrones a Modularizar (Splitters, Scrollbars y Dropdowns)

Tras realizar una búsqueda más exhaustiva en el resto de los proyectos (`native-mail`, `native-notes` y `native-excalidraw`), he encontrado varios patrones de diseño que actualmente se programan "a mano" en cada ciclo de eventos y que piden a gritos ser abstraídos en `libnativegui`.

## 1. Paneles Divisores Redimensionables (Splitters)

En proyectos como `native-mail` y `native-notes`, la interfaz está dividida en columnas (ej. panel de carpetas, lista de notas, editor de notas). 

**El problema actual:**
En `main.c` de estos proyectos, se gestiona el estado de arrastre manualmente con variables globales y números mágicos:
```c
int splitter_x1 = 200;
int is_dragging_splitter1 = 0;

// Y en el ciclo de eventos:
if (ev.data.mouse_btn.x >= splitter_x1 - 5 && ev.data.mouse_btn.x <= splitter_x1 + 5) {
    is_dragging_splitter1 = 1;
}
```

**Propuesta de Modularización (`GW_Splitter`):**
Se debería crear un gestor de *Layouts* en `libnativegui`.
```c
typedef struct {
    int x, y, w, h;
    int split_position; // Posición actual del divisor
    int min_left, min_right; // Límites para evitar que colapse
    int is_dragging;
    int orientation; // Horizontal o Vertical
} GW_Splitter;

// El usuario llama a esta función que dibuja el separador y actualiza 'split_position' si se arrastra.
void GW_DrawAndHandleSplitter(GW_Window* win, GW_Splitter* splitter, int mouse_x, int mouse_y, int mouse_down);
```
Con esto, el usuario simplemente crea el *struct* y deja que la librería maneje el *hit-box* (los ±5 píxeles) y el cambio del cursor al icono de redimensión.

## 2. Barras de Desplazamiento (Scrollbars)

En `native-notes`, se encontró la variable global `is_dragging_scrollbar = 0`.
Combinado con los índices manuales de scroll horizontal y vertical que vimos en las tablas de `FTIRdex`, es evidente que `libnativegui` carece de una abstracción de barra de desplazamiento.

**Propuesta de Modularización (`GW_Scrollbar`):**
Una barra de desplazamiento reutilizable que pueda acoplarse a otras entidades.
```c
typedef struct {
    int x, y, w, h;
    int content_size; // Tamaño total del contenido (ej. 2000px)
    int view_size;    // Tamaño de la vista actual (ej. 500px)
    int current_scroll; // El valor de retorno/estado
    int is_dragging;
} GW_Scrollbar;

// Dibuja la barra gris y la "pestaña" interactiva. Retorna true si el scroll cambió.
int GW_DrawAndHandleScrollbar(GW_Window* win, GW_Scrollbar* sb, int mx, int my, int m_down, int m_wheel);
```
Esto eliminaría docenas de líneas de código matemático complejo para calcular el tamaño de la pestaña del scroll (`thumb_size = view_size / content_size`) en cada aplicación.

## 3. Menús Desplegables (Dropdowns / ComboBox)

En `native-excalidraw` y `FTIRdex`, existen menús contextuales y menús "Hamburguesa" superpuestos.
Actualmente se gestionan con variables como `active_dropdown`, dibujando rectángulos que tapan la UI principal y previniendo que los clics lleguen a los elementos inferiores manualmente.

**Propuesta de Modularización (`GW_Dropdown`):**
Dado que un dropdown es básicamente un botón que al hacerle clic despliega una lista (una tabla pequeña de 1 columna), se podría reutilizar la entidad `GW_Table`.

```c
typedef struct {
    GW_Button button; // El botón principal que muestra el valor seleccionado
    const char** options;
    int num_options;
    int selected_index;
    int is_open;
} GW_ComboBox;

// Retorna true si la selección cambió. 
// Gestiona el dibujo Z-Index superpuesto automáticamente.
int GW_DrawAndHandleComboBox(GW_Window* win, GW_ComboBox* combo, GW_Font* font, int mx, int my, int clicked);
```

### Conclusión Estratégica
Actualmente, los proyectos usan `libnativegui` más como un simple puente hacia el búfer de píxeles (`SDL_Renderer` / GDI) en lugar de un *framework* de UI. Mover los Splitters, Scrollbars, Botones, Tablas y Dropdowns al núcleo de `libnativegui` transformará la librería en un verdadero motor **IMGUI (Immediate Mode GUI)** moderno.
